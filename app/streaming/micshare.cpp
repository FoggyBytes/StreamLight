#include "micshare.h"

#include "backend/identitymanager.h"
#include "clipboardcrypto.h"

#include "SDL_compat.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <openssl/crypto.h>

#include <vector>

namespace
{
    // StreamTweak may hear of the stream a moment after we do; one just started waits 10 s before
    // it takes a stream on. So "no stream" is asked again for a while before it is believed.
    constexpr quint64 RetryMs = 2000;
    constexpr int MaxSilences = 10;

    // Times the host may lose the session and get it back by itself, in one stream.
    constexpr int MaxRestarts = 3;

    // STATS replies already on their way when the session started know nothing of it.
    constexpr quint64 SettleMs = 3000;

    // Without a STATS reply that names our session for this long, the microphone is closed here:
    // nobody can say any more that the host still wants it. Asked every second, each time for 3 s
    // at most, so a few lost in a row pass unnoticed. The host gives up after 30 s by itself.
    constexpr quint64 UnconfirmedMs = 10000;

    // A session the host closed about its own 30 s after the start: in all that time it heard nothing,
    // not even the packet a muted microphone sends every second. What gets lost on the way looks so.
    constexpr quint64 UnheardEarlyMs = 1000;    // the host counts from a moment before we do
    constexpr quint64 UnheardLateMs = 10000;    // and STATS tells us a moment later

    constexpr int EndTimeoutMs = 1000;
}

quint64 MicShare::s_HostIdleMs = 30000;     // StreamTweak's MicShare.DefaultIdleMs

MicShare::MicShare(const QString& hostAddress, const QString& hostName, const QString& device, bool muted, QObject* parent)
    : QObject(parent),
      m_Host(hostAddress),
      m_HostName(hostName),
      m_Device(device),
      m_Bridge(this),
      m_Muted(muted)
{
}

MicShare::~MicShare()
{
    // finish() normally ran; the sender stops by itself, this only keeps the order plain.
    m_Sender.stop();
}

void MicShare::start()
{
    m_Silences = m_Restarts = m_Unheard = 0;
    m_Lost = false;
    ask();
}

void MicShare::ask()
{
    if (m_Asking || m_Active || m_Finishing)
        return;
    m_RetryAtMs = 0;
    m_Asking = true;
    if (!m_Reason.isEmpty()) {
        m_Reason.clear();
        emit changed();
    }
    const int ask = ++m_Ask;
    m_Bridge.requestMicStart(m_Host, [this, ask](const QString& reply) {
        // ⚠️ Not even a MICEND for a yes that comes too late: it would end the session of the MICSTART
        // that took its place. The host closed this one with the approval.
        if (ask == m_Ask)
            onStartReply(reply);
    });
}

void MicShare::fail(const QString& reason, bool needsHost, const QString& detail, const QString& title)
{
    m_Reason = reason;
    m_NeedsHost = needsHost;
    emit changed();
    emit problem((title.isEmpty() ? tr("Microphone not shared") : title) + QLatin1Char('\n') + detail);
}

// Silence, whatever is behind it: StreamTweak closed or not installed, the network, a firewall.
QString MicShare::notReachable() const
{
    return tr("StreamTweak is not reachable on %1").arg(m_HostName);
}

// StreamTweak answers and the microphone does not last. Nothing here tells a firewall from a bad
// network, so neither is blamed.
void MicShare::failInterrupted()
{
    fail(tr("Connection interrupted"), false, tr("Check the network and firewall on %1").arg(m_HostName),
         tr("Microphone connection interrupted"));
}

void MicShare::failNotApproved()
{
    fail(tr("Not approved"), true, tr("This device is not approved on %1").arg(m_HostName));
}

void MicShare::retryIn(quint64 ms)
{
    m_RetryAtMs = SDL_GetTicks64() + ms;
}

void MicShare::onStartReply(const QString& reply)
{
    m_Asking = false;
    if (m_Finishing)
        return;     // finish() sent MICEND after this MICSTART

    if (reply.startsWith(QLatin1Char('{'))) {
        if (openSession(reply)) {
            m_Silences = 0;
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Microphone: shared with the host%s", m_Muted ? ", muted" : "");
            return;
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Microphone: MICSTART answer not understood");
        m_Bridge.sendMicEnd(m_Host);
        fail(tr("Could not start"), false, tr("StreamTweak on %1 answered, but it could not start").arg(m_HostName));
        return;
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Microphone: MICSTART answered %s",
                reply.isEmpty() ? "nothing" : qPrintable(reply.left(24)));

    if (reply.isEmpty() || reply == QLatin1String("ERR_NO_STREAM")) {
        if (++m_Silences < MaxSilences) {
            retryIn(RetryMs);
            return;
        }
        if (reply.isEmpty())
            fail(tr("Not reachable"), false, notReachable());
        else
            fail(tr("No stream seen there"), false, tr("StreamTweak on %1 does not see this stream").arg(m_HostName));
    }
    else if (reply == QLatin1String("ERR_NOT_ALLOWED"))
        fail(tr("Off on the host"), true, tr("Off in StreamTweak on %1").arg(m_HostName));
    else if (reply == QLatin1String("ERR_NO_DEVICE"))
        fail(tr("Set it up on the host"), true, tr("Set it up in StreamTweak on %1").arg(m_HostName));
    else if (reply == QLatin1String("ERR_BUSY"))
        fail(tr("In use elsewhere"), false, tr("Another device is using it on %1").arg(m_HostName));
    else if (reply == QLatin1String("ERR_UNAUTHORIZED"))
        failNotApproved();
    else if (reply == QLatin1String("ERR_PORT"))
        fail(tr("Port taken on the host"), false, tr("UDP port 47997 is taken on %1").arg(m_HostName));
    else
        fail(tr("StreamTweak 10.8.0"), true, tr("Needs StreamTweak 10.8.0 on %1").arg(m_HostName));
}

bool MicShare::openSession(const QString& json)
{
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    const int port = o.value(QStringLiteral("port")).toInt();
    const QString sid = o.value(QStringLiteral("sid")).toString();
    if (o.value(QStringLiteral("v")).toInt() != 1 || port < 1 || port > 65535 ||
        o.value(QStringLiteral("rate")).toInt() != MicPacket::SampleRate ||
        o.value(QStringLiteral("frame_ms")).toInt() != MicPacket::FrameMs)
        return false;

    const QByteArray sidBytes = QByteArray::fromHex(sid.toLatin1());
    const QByteArray wrapped = QByteArray::fromBase64(o.value(QStringLiteral("key")).toString().toLatin1());
    std::string pem = IdentityManager::get()->getPrivateKey().toStdString();
    std::vector<unsigned char> key;
    const bool opened = ClipboardCrypto::unwrapKey(pem, std::vector<unsigned char>(wrapped.begin(), wrapped.end()), key);
    OPENSSL_cleanse(&pem[0], pem.size());

    const bool started = opened &&
        m_Sender.start(m_Host.toStdString(), port, key,
                       std::vector<unsigned char>(sidBytes.begin(), sidBytes.end()),
                       m_Device.toStdString(), m_Muted);
    if (!key.empty())
        OPENSSL_cleanse(key.data(), key.size());
    if (!started)
        return false;

    m_Sid = sid;
    m_Port = port;
    m_Active = true;
    m_NotOurs = 0;
    m_SaidNoMicrophone = false;
    m_StartedAtMs = m_ConfirmedAtMs = SDL_GetTicks64();
    m_Reason.clear();
    emit changed();
    // Taken up again after one the host never heard: "Microphone on" every half minute would be noise,
    // and not true.
    if (m_Unheard == 0) {
        if (m_Muted)
            emit muted();
        else
            emit live();
    }
    return true;
}

void MicShare::poll()
{
    if (m_Finishing)
        return;
    if (m_RetryAtMs != 0 && SDL_GetTicks64() >= m_RetryAtMs)
        ask();
    if (!m_Active)
        return;

    if (SDL_GetTicks64() - m_ConfirmedAtMs > UnconfirmedMs) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Microphone: closed, StreamTweak has not answered for %d s",
                    static_cast<int>(UnconfirmedMs / 1000));
        stopLocal();
        m_Lost = true;
        emit changed();
        emit problem(tr("Microphone not shared\n%1").arg(notReachable()));
        return;
    }

    // Said when it happens and again only after it has worked.
    const MicSender::State state = m_Sender.state();
    if (state == MicSender::NoMicrophone && !m_SaidNoMicrophone) {
        m_SaidNoMicrophone = true;
        m_Reason = tr("None on this device");
        m_NeedsHost = false;
        emit changed();
        emit problem(tr("No microphone on this device"));
    }
    else if (state == MicSender::Live && m_SaidNoMicrophone) {
        m_SaidNoMicrophone = false;
        m_Reason.clear();
        emit changed();
        emit live();
    }
}

void MicShare::toggleMuted()
{
    if (m_Finishing)
        return;
    if (status() == Failed) {
        // It could not start, or went to another device: the same buttons ask for it again. Not
        // a mute — one cannot silence what is not heard.
        start();
        return;
    }
    if (!m_Active) {
        // Still connecting: it opens muted, or not, as asked now. ⚠️ Never ignored: whoever presses
        // mute in the first seconds must not be heard a moment later.
        m_Muted = !m_Muted;
        emit changed();
        if (m_Muted)
            emit muted();
        return;
    }
    m_Muted = !m_Muted;
    m_Sender.setMuted(m_Muted);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Microphone: %s", m_Muted ? "muted" : "unmuted");
    emit changed();
    if (m_Muted)
        emit muted();
    else
        emit live();
}

void MicShare::onHostSession(const QString& sid)
{
    if (m_Finishing)
        return;
    if (m_Lost) {
        // It answers again. Whatever it names, ours was closed here: only a new one opens the microphone.
        m_Lost = false;
        if (++m_Restarts <= MaxRestarts)
            ask();
        else
            failInterrupted();
        return;
    }
    if (!m_Active)
        return;
    if (sid == m_Sid) {
        m_ConfirmedAtMs = SDL_GetTicks64();
        m_NotOurs = 0;
        return;
    }
    if (SDL_GetTicks64() - m_StartedAtMs < SettleMs || ++m_NotOurs < 2)
        return;

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Microphone: %s",
                sid.isEmpty() ? "the host closed the session" : "taken over by another device");
    const quint64 lived = SDL_GetTicks64() - m_StartedAtMs;
    const bool unheard = sid.isEmpty() && lived + UnheardEarlyMs >= s_HostIdleMs && lived <= s_HostIdleMs + UnheardLateMs;
    m_Unheard = unheard ? m_Unheard + 1 : 0;
    if (unheard)
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Microphone: the host heard nothing for %d s (UDP %d)",
                    static_cast<int>(s_HostIdleMs / 1000), m_Port);
    stopLocal();
    if (!sid.isEmpty())
        fail(tr("In use elsewhere"), false, tr("Another device is using it on %1").arg(m_HostName));
    else if (++m_Restarts <= MaxRestarts)
        ask();
    else if (m_Unheard >= MaxRestarts)
        failInterrupted();
    else
        fail(tr("Closed by the host"), false, tr("StreamTweak on %1 closed it").arg(m_HostName));
}

void MicShare::onHostRefused()
{
    if (m_Finishing || (!m_Active && !m_Lost && !m_Asking && m_RetryAtMs == 0))
        return;
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Microphone: closed, this device is not approved on the host");
    m_Ask++;
    m_Asking = false;
    m_RetryAtMs = 0;
    stopLocal();
    m_Lost = false;
    failNotApproved();
}

// Silent from here on; the microphone closes on the sender's own thread, which is not waited for.
void MicShare::stopLocal()
{
    m_Active = false;
    m_Sid.clear();
    m_Reason.clear();
    m_Sender.halt();
}

void MicShare::stopCapture()
{
    if (m_Finishing)
        return;
    m_Finishing = true;
    m_EndOwed = m_Active || m_Asking || m_Lost;
    stopLocal();
}

void MicShare::finish()
{
    stopCapture();
    m_Sender.stop();
    if (!m_EndOwed)
        return;
    m_EndOwed = false;
    m_Bridge.requestSync(m_Host, QStringLiteral("MICEND"), EndTimeoutMs);
}
