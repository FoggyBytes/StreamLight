#include "StreamTweakBridge.h"
#include "backend/identitymanager.h"
#include "backend/lineframing.h"

#include <QByteArray>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QMutex>
#include <QStringList>
#include <QSysInfo>
#include <QTcpSocket>
#include <QTextStream>
#include <QTimer>

#include <atomic>
#include <memory>

#include <openssl/evp.h>
#include <openssl/pem.h>

StreamTweakBridge::StreamTweakBridge(QObject* parent)
    : QObject(parent)
{
}

StreamTweakBridge::~StreamTweakBridge()
{
    // No callback may run from here on (6.3.1). A request still in flight owns a socket that
    // is our child, and children are deleted after this body — by which time the object that
    // made the request is itself being destroyed (every owner holds its bridge as a member).
    // A connected socket aborts in its own destructor, and aborting can emit disconnected(),
    // whose handler here calls the owner's callback on a half-destroyed owner. Cutting the
    // sockets' connections first makes that impossible, whatever the socket does as it goes.
    for (QTcpSocket* socket : findChildren<QTcpSocket*>(Qt::FindDirectChildrenOnly))
        socket->disconnect();
}

// ── Authentication helpers ──────────────────────────────────────────────────

QByteArray StreamTweakBridge::signPayload(const QByteArray& payload)
{
    QByteArray keyPem = IdentityManager::get()->getPrivateKey();
    if (keyPem.isEmpty())
        return {};

    // 8.8.2: the key is parsed once and kept. Every command to the host is signed (several a
    // second with the Home on screen, one a second during a stream) and each signature used to
    // parse the PEM again. Kept with the PEM it came from, so a new identity is never signed
    // with the old key; each signature works on its own reference.
    static QMutex s_KeyLock;
    static QByteArray s_KeyPem;
    static EVP_PKEY* s_Key = nullptr;

    EVP_PKEY* pkey = nullptr;
    {
        QMutexLocker locker(&s_KeyLock);
        if (s_Key == nullptr || s_KeyPem != keyPem) {
            BIO* bio = BIO_new_mem_buf(keyPem.constData(), keyPem.size());
            if (!bio)
                return {};
            EVP_PKEY* parsed = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
            BIO_free(bio);
            if (!parsed)
                return {};
            if (s_Key != nullptr)
                EVP_PKEY_free(s_Key);
            s_Key = parsed;
            s_KeyPem = keyPem;
        }
        EVP_PKEY_up_ref(s_Key);
        pkey = s_Key;
    }

    QByteArray sig;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (ctx &&
        EVP_DigestSignInit(ctx, nullptr, EVP_sha256(), nullptr, pkey) == 1 &&
        EVP_DigestSignUpdate(ctx, payload.constData(), payload.size()) == 1) {
        size_t len = 0;
        if (EVP_DigestSignFinal(ctx, nullptr, &len) == 1) {
            sig.resize(static_cast<int>(len));
            if (EVP_DigestSignFinal(ctx, reinterpret_cast<unsigned char*>(sig.data()), &len) == 1)
                sig.resize(static_cast<int>(len));
            else
                sig.clear();
        }
    }
    if (ctx)
        EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(pkey);
    return sig;
}

QString StreamTweakBridge::buildAuthLine(const QString& command)
{
    QString uid = IdentityManager::get()->getUniqueId();
    // ⚠️ 8.8.3 (StreamTweak #17): never the same millisecond twice. RSA PKCS#1 v1.5 signatures are
    // deterministic, so two identical commands signed in the same millisecond carry the SAME
    // signature, and the host refuses the second as a replay. The Home can ask the same thing twice
    // at once (a probe timer and a reply that triggers the same request); each signed line now
    // gets a timestamp past the previous one. One counter for every bridge in the process.
    static std::atomic<qint64> s_LastTs { 0 };
    qint64 ts = QDateTime::currentMSecsSinceEpoch();
    qint64 last = s_LastTs.load();
    while (true) {
        const qint64 next = ts > last ? ts : last + 1;
        if (s_LastTs.compare_exchange_weak(last, next)) { ts = next; break; }
    }
    QByteArray payload = (uid + "\n" + QString::number(ts) + "\n" + command).toUtf8();
    QByteArray sig = signPayload(payload);
    if (sig.isEmpty())
        return QString();
    return QStringLiteral("AUTH1 %1 %2 %3")
        .arg(uid)
        .arg(ts)
        .arg(QString::fromLatin1(sig.toBase64()));
}

// ── Fire-and-forget commands ────────────────────────────────────────────────

// sendPrepare() was removed in 4.6.0 together with the PREPARE verb it sent. It meant
// "apply the target you have configured", and StreamTweak 8.1.0 no longer configures one:
// the client names the speed it wants in SETSPEED.
//
// (sendRestore() is further down and in use: it is how the client puts the host's link back
//  when the user answers the prompt. This note used to say it had been removed.)

// ⚠️ 8.8.4: never SHUTDOWN_UPDATE any more. The update it asks for is one staged for a shut down,
// while the "pending" the Power dialog shows is installed and waiting for a restart — the host
// simply shut down and the update stayed (§120). Restart finishes those, with POWER.
void StreamTweakBridge::sendShutdown(const QString& hostAddress)
{
    sendCommand(hostAddress, QStringLiteral("SHUTDOWN"));
}

void StreamTweakBridge::requestPowerCaps(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("POWERCAPS"), std::move(onResult));
}

void StreamTweakBridge::sendPower(const QString& hostAddress, const QString& mode, bool installUpdates,
                                  ResponseCallback onResult)
{
    QString command = QStringLiteral("POWER ") + mode.toUpper();
    if (installUpdates)
        command += QStringLiteral(" UPDATE");
    sendRequest(hostAddress, command, std::move(onResult));
}

void StreamTweakBridge::sendCommand(const QString& hostAddress, const QString& command)
{
    // Authenticated: AUTH1 line then the command. The reply ("OK") is discarded.
    QStringList lines;
    QString auth = buildAuthLine(command);
    if (!auth.isEmpty())
        lines << auth;
    lines << command;
    sendRawRequest(hostAddress, lines, nullptr);
}

// ── Query commands ──────────────────────────────────────────────────────────

void StreamTweakBridge::sendRequest(const QString& hostAddress,
                                    const QString& command,
                                    ResponseCallback onResult)
{
    QStringList lines;
    QString auth = buildAuthLine(command);
    if (!auth.isEmpty())
        lines << auth;
    lines << command;
    sendRawRequest(hostAddress, lines, std::move(onResult));
}

void StreamTweakBridge::sendRawRequest(const QString& hostAddress,
                                       const QStringList& lines,
                                       ResponseCallback onResult)
{
    // Each request owns its socket (parented to the bridge for lifetime safety)
    // and its own callback, so concurrent requests cannot cross-talk.
    QTcpSocket* socket = new QTcpSocket(this);

    auto buffer = std::make_shared<QByteArray>();
    auto done   = std::make_shared<bool>(false);

    // Invokes onResult exactly once, then tears the socket down. Safe to call from
    // any of the socket's slots — the 'done' guard collapses extra calls to no-ops.
    auto finish = [socket, done, onResult](const QString& result) {
        if (*done)
            return;
        *done = true;
        if (onResult)
            onResult(result);
        socket->abort();
        socket->deleteLater();
    };

    // Watchdog: guarantees onResult fires even if the host accepts the connection
    // but never sends a newline-terminated reply (half-open).
    QTimer* watchdog = new QTimer(socket);
    watchdog->setSingleShot(true);
    watchdog->setInterval(ResponseTimeoutMs);
    QObject::connect(watchdog, &QTimer::timeout, socket,
                     [finish]() { finish(QString()); });

    QObject::connect(socket, &QAbstractSocket::errorOccurred, socket,
                     [finish](QAbstractSocket::SocketError) { finish(QString()); });

    QObject::connect(socket, &QTcpSocket::connected, socket, [socket, lines]() {
        QTextStream stream(socket);
        for (const QString& line : lines)
            stream << line << "\n";
        stream.flush();
    });

    // Accumulate until the protocol's '\n' terminator arrives (handles replies
    // split across multiple TCP segments, e.g. large APPSTORES payloads).
    QObject::connect(socket, &QTcpSocket::readyRead, socket,
                     [socket, buffer, finish]() {
        buffer->append(socket->readAll());
        int nl = buffer->indexOf('\n');
        if (LineFraming::isOversized(static_cast<size_t>(buffer->size()), nl, static_cast<size_t>(MaxReplyBytes)))
            finish(QString());
        else if (nl >= 0)
            finish(QString::fromUtf8(buffer->left(nl)).trimmed());
    });

    // If the peer closes without ever sending a newline, fall back to whatever
    // was buffered rather than reporting an empty response.
    QObject::connect(socket, &QTcpSocket::disconnected, socket,
                     [buffer, finish]() {
        int nl = buffer->indexOf('\n');
        if (LineFraming::isOversized(static_cast<size_t>(buffer->size()), nl, static_cast<size_t>(MaxReplyBytes)))
            finish(QString());
        else
            finish(QString::fromUtf8(nl >= 0 ? buffer->left(nl) : *buffer).trimmed());
    });

    watchdog->start();
    socket->connectToHost(hostAddress, BridgePort);
}

void StreamTweakBridge::requestStatus(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("STATUS"), std::move(onResult));
}

void StreamTweakBridge::requestStats(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("STATS"), std::move(onResult));
}

void StreamTweakBridge::requestGameState(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("GAMESTATE"), std::move(onResult));
}

void StreamTweakBridge::requestGameAlive(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("GAMEALIVE"), std::move(onResult));
}

void StreamTweakBridge::toggleTouchKeyboard(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("KEYBOARD"), std::move(onResult));
}

// requestSessionId() (SESSIONID) was removed in 4.6.0: like sendRestore(), it had no
// callers in any version. Telemetry carries its own session id in the SESSIONDATA batch,
// so the client never had to ask for one.

void StreamTweakBridge::requestTailscale(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("TAILSCALE"), std::move(onResult));
}

void StreamTweakBridge::requestAppStores(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("APPSTORES"), std::move(onResult));
}

void StreamTweakBridge::requestUpdateState(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("UPDATESTATE"), std::move(onResult));
}

void StreamTweakBridge::requestLockState(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("LOCKSTATE"), std::move(onResult));
}

void StreamTweakBridge::sendUnlockBegin(const QString& hostAddress)
{
    sendCommand(hostAddress, QStringLiteral("UNLOCKBEGIN"));
}

void StreamTweakBridge::sendUnlockEnd(const QString& hostAddress)
{
    sendCommand(hostAddress, QStringLiteral("UNLOCKEND"));
}

void StreamTweakBridge::requestNetInfo(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("NETINFO"), std::move(onResult));
}

void StreamTweakBridge::sendRestore(const QString& hostAddress, ResponseCallback onResult)
{
    // "I have finished" — sent only when the user deliberately stops the session, never on a
    // plain disconnect, which the host must be free to treat as a resumable pause. It is the
    // only way the host can know a *Desktop* session is over: there is no process to watch.
    sendRequest(hostAddress, QStringLiteral("RESTORE"), std::move(onResult));
}

void StreamTweakBridge::sendSetSpeed(const QString& hostAddress, quint64 mbps, ResponseCallback onResult)
{
    // Speeds travel as plain numbers: the driver's display strings ("1.0 Gbps Full
    // Duplex") vary by vendor and can be localized, so the client never parses them.
    sendRequest(hostAddress,
                QStringLiteral("SETSPEED ") + QString::number(mbps),
                std::move(onResult));
}

void StreamTweakBridge::sendUpdateCheck(const QString& hostAddress)
{
    sendCommand(hostAddress, QStringLiteral("UPDATECHECK"));
}

void StreamTweakBridge::sendUpdateNow(const QString& hostAddress, const QString& scope)
{
    // scope: "SEC" (security+critical+defender) or "ALL" (everything except upgrades).
    sendCommand(hostAddress, QStringLiteral("UPDATE_NOW ") + scope);
}

void StreamTweakBridge::requestUpdateProgress(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("UPDATEPROGRESS"), std::move(onResult));
}

// ── Shared clipboard (StreamTweak 8.7.0, §79) ───────────────────────────────

void StreamTweakBridge::requestClipKey(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("CLIPKEY"), std::move(onResult));
}

void StreamTweakBridge::sendClipSet(const QString& hostAddress, const QString& sealedB64,
                                    ResponseCallback onResult)
{
    // AUTH1 signs the verb; the sealed line after it carries its own integrity (AES-GCM).
    QStringList lines;
    QString auth = buildAuthLine(QStringLiteral("CLIPSET"));
    if (!auth.isEmpty())
        lines << auth;
    lines << QStringLiteral("CLIPSET") << sealedB64;
    sendRawRequest(hostAddress, lines, std::move(onResult));
}

void StreamTweakBridge::requestClipGet(const QString& hostAddress, ResponseCallback onResult)
{
    sendRequest(hostAddress, QStringLiteral("CLIPGET"), std::move(onResult));
}

QString StreamTweakBridge::requestSync(const QString& hostAddress, const QString& command, int timeoutMs)
{
    // Same reason as sendSessionDataSync(): the stream's event loop has returned and the Qt
    // loop is not running yet, so an async socket would never complete.
    //
    // One deadline for the whole exchange (6.3.1). Each wait used to get the full timeout of
    // its own, so a host that trickled its reply a few bytes at a time held the end of the
    // stream for as long as it kept doing so — with the window already gone and the user
    // looking at nothing.
    const QDeadlineTimer deadline(timeoutMs);
    QTcpSocket socket;
    socket.connectToHost(hostAddress, BridgePort);
    if (!socket.waitForConnected(static_cast<int>(deadline.remainingTime())))
        return QString();

    QTextStream stream(&socket);
    QString auth = buildAuthLine(command);
    if (!auth.isEmpty())
        stream << auth << "\n";
    stream << command << "\n";
    stream.flush();

    QByteArray reply;
    while (!reply.contains('\n') && reply.size() <= MaxReplyBytes && !deadline.hasExpired()
           && socket.waitForReadyRead(static_cast<int>(deadline.remainingTime()))) {
        reply += socket.readAll();
        if (LineFraming::isOversized(static_cast<size_t>(reply.size()), reply.indexOf('\n'), static_cast<size_t>(MaxReplyBytes)))
            return QString();
    }
    if (LineFraming::isOversized(static_cast<size_t>(reply.size()), reply.indexOf('\n'), static_cast<size_t>(MaxReplyBytes)))
        return QString();
    socket.disconnectFromHost();
    int nl = reply.indexOf('\n');
    return QString::fromUtf8(nl >= 0 ? reply.left(nl) : reply).trimmed();
}

// ── Capability negotiation / enrollment (unauthenticated bootstrap) ─────────

void StreamTweakBridge::requestHostSection(const QString& hostAddress, const QString& verb,
                                           ResponseCallback onResult)
{
    sendRequest(hostAddress, verb, std::move(onResult));
}

void StreamTweakBridge::sendHostSetting(const QString& hostAddress, const QString& command,
                                        ResponseCallback onResult)
{
    sendRequest(hostAddress, command, std::move(onResult));
}

void StreamTweakBridge::requestCaps(const QString& hostAddress, ResponseCallback onResult)
{
    sendRawRequest(hostAddress, QStringList{ QStringLiteral("CAPS") }, std::move(onResult));
}

void StreamTweakBridge::enroll(const QString& hostAddress, const QString& pin, ResponseCallback onResult)
{
    QString    uid     = IdentityManager::get()->getUniqueId();
    QByteArray certB64 = IdentityManager::get()->getCertificate().toBase64();
    // Send our machine hostname (base64, so spaces/non-ASCII can't break the line)
    // so the host shows a readable device name instead of a bare IP.
    QByteArray nameB64 = QSysInfo::machineHostName().toUtf8().toBase64();

    QStringList lines;
    lines << (QStringLiteral("ENROLL ") + uid + QStringLiteral(" ") + pin
              + QStringLiteral(" ") + QString::fromLatin1(nameB64));
    lines << QString::fromLatin1(certB64);
    sendRawRequest(hostAddress, lines, std::move(onResult));
}

// ── Session telemetry ───────────────────────────────────────────────────────

void StreamTweakBridge::sendSessionData(const QString& hostAddress, const QString& jsonPayload)
{
    // Protocol: AUTH1 line, then "SESSIONDATA", then the compact JSON payload.
    QStringList lines;
    QString auth = buildAuthLine(QStringLiteral("SESSIONDATA"));
    if (!auth.isEmpty())
        lines << auth;
    lines << QStringLiteral("SESSIONDATA");
    lines << jsonPayload;
    sendRawRequest(hostAddress, lines, nullptr);
}

void StreamTweakBridge::sendSessionDataSync(const QString& hostAddress, const QString& jsonPayload)
{
    // Synchronous send: used only for the final flush in flushAndStop(), where
    // exec() has already returned and the Qt event loop is not running, so an
    // async socket would never complete its connected/readyRead cycle.
    QTcpSocket socket;
    socket.connectToHost(hostAddress, BridgePort);
    if (!socket.waitForConnected(2000))
        return;

    QTextStream stream(&socket);
    QString auth = buildAuthLine(QStringLiteral("SESSIONDATA"));
    if (!auth.isEmpty())
        stream << auth << "\n";
    stream << "SESSIONDATA\n" << jsonPayload << "\n";
    stream.flush();

    socket.waitForBytesWritten(2000);
    socket.disconnectFromHost();
}
