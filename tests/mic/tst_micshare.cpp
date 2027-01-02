// MicShare against a StreamTweak that answers what each test tells it to. The bridge and the
// identity are replaced here, by their own headers; the microphone is absent (MicRecorder::s_None).
#include "HostMetricsPoller.h"
#include "backend/identitymanager.h"
#include "streaming/micrecorder.h"
#include "streaming/micshare.h"

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSslKey>
#include <QStringList>
#include <QThread>
#include <QUdpSocket>

#include <cstdio>
#include <cstdlib>
#include <functional>

static int s_Failed = 0;
static void check(bool ok, const char* what)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        s_Failed++;
}

// ── The host ────────────────────────────────────────────────────────────────

static EVP_PKEY* s_Key = nullptr;
static QStringList s_Script;        // the answers to MICSTART, in order; the last one repeats
static QStringList s_Asked;         // what was sent
static int s_Sid = 0;
static int s_Port = 47997;          // where an accepted microphone sends
static bool s_Hold = false;         // answers to MICSTART wait for deliver()
static QList<std::function<void()>> s_Held;

static void deliver(int i)
{
    if (i < s_Held.size())
        s_Held.at(i)();
    else
        check(false, "  an answer to deliver");
}

static QString accepted()
{
    unsigned char key[32] = { 7 }, wrapped[512];
    size_t n = sizeof(wrapped);
    EVP_PKEY_CTX* c = EVP_PKEY_CTX_new(s_Key, nullptr);
    EVP_PKEY_encrypt_init(c);
    EVP_PKEY_CTX_set_rsa_padding(c, RSA_PKCS1_OAEP_PADDING);
    EVP_PKEY_CTX_set_rsa_oaep_md(c, EVP_sha256());
    EVP_PKEY_CTX_set_rsa_mgf1_md(c, EVP_sha256());
    EVP_PKEY_encrypt(c, wrapped, &n, key, sizeof(key));
    EVP_PKEY_CTX_free(c);
    return QStringLiteral("{\"v\":1,\"port\":%3,\"sid\":\"%1\",\"key\":\"%2\",\"rate\":24000,\"frame_ms\":10}")
        .arg(++s_Sid, 8, 16, QLatin1Char('0'))
        .arg(QString::fromLatin1(QByteArray(reinterpret_cast<char*>(wrapped), static_cast<int>(n)).toBase64()))
        .arg(s_Port);
}

static QString sid() { return QStringLiteral("%1").arg(s_Sid, 8, 16, QLatin1Char('0')); }

StreamTweakBridge::StreamTweakBridge(QObject* parent) : QObject(parent) {}
StreamTweakBridge::~StreamTweakBridge() {}

void StreamTweakBridge::requestMicStart(const QString&, ResponseCallback onResult)
{
    s_Asked << QStringLiteral("MICSTART");
    QString reply = s_Script.size() > 1 ? s_Script.takeFirst() : s_Script.value(0);
    if (reply == QLatin1String("yes"))
        reply = accepted();
    if (s_Hold) {
        s_Held << [onResult, reply]() { onResult(reply); };
        return;
    }
    QMetaObject::invokeMethod(this, [onResult, reply]() { onResult(reply); }, Qt::QueuedConnection);
}

static QString s_Stats;             // the answer to every STATS
void StreamTweakBridge::requestStats(const QString&, ResponseCallback onResult)
{
    const QString reply = s_Stats;
    QMetaObject::invokeMethod(this, [onResult, reply]() { onResult(reply); }, Qt::QueuedConnection);
}

void StreamTweakBridge::sendMicEnd(const QString&) { s_Asked << QStringLiteral("MICEND"); }

QString StreamTweakBridge::requestSync(const QString&, const QString& command, int)
{
    s_Asked << command;
    return QStringLiteral("OK");
}

IdentityManager* IdentityManager::s_Im = nullptr;
IdentityManager::IdentityManager() {}
IdentityManager* IdentityManager::get() { return s_Im ? s_Im : (s_Im = new IdentityManager()); }
QByteArray IdentityManager::getPrivateKey()
{
    BIO* b = BIO_new(BIO_s_mem());
    PEM_write_bio_PrivateKey(b, s_Key, nullptr, nullptr, 0, nullptr, nullptr);
    char* p = nullptr;
    const long n = BIO_get_mem_data(b, &p);
    QByteArray pem(p, static_cast<int>(n));
    BIO_free(b);
    return pem;
}

// ── The stream ──────────────────────────────────────────────────────────────

struct Stream
{
    MicShare mic;
    QStringList said;

    Stream(const QStringList& script, bool muted = false)
        : mic(QStringLiteral("127.0.0.1"), QStringLiteral("FOGGY"), QString(), muted, nullptr)
    {
        s_Script = script;
        s_Asked.clear();
        QObject::connect(&mic, &MicShare::live, [this]() { said << QStringLiteral("live"); });
        QObject::connect(&mic, &MicShare::muted, [this]() { said << QStringLiteral("muted"); });
        QObject::connect(&mic, &MicShare::problem, [this](const QString& t) { said << t.section(QLatin1Char('\n'), -1); });
        mic.start();
    }

    // The event loop of a session: wakes often, STATS once in a while.
    void go(int ms, const QString& hostSays = QString())
    {
        QElapsedTimer t;
        t.start();
        qint64 stats = 0;
        while (t.elapsed() < ms) {
            QCoreApplication::processEvents();
            mic.poll();
            if (!hostSays.isNull() && t.elapsed() >= stats) {
                mic.onHostSession(hostSays);
                stats += 250;
            }
            QThread::msleep(10);
        }
    }
    int asked(const char* what) const { return s_Asked.count(QLatin1String(what)); }
};

static const QString NoMic = QStringLiteral("No microphone on this device");

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    MicRecorder::s_None = true;
    s_Key = EVP_RSA_gen(2048);
    setvbuf(stdout, nullptr, _IONBF, 0);

    // All of it, or one part of seven: they share nothing, and wait for most of the time.
    const auto part = [&](int n) { return argc < 2 || atoi(argv[1]) == n; };

    if (part(1)) {
    {
        Stream s({ QStringLiteral("yes") });
        s.go(300);
        check(s.said == QStringList({ QStringLiteral("live"), NoMic }), "starts, and says when there is no microphone");
        s.mic.toggleMuted();
        check(s.mic.isMuted() && s.said.last() == QLatin1String("muted"), "the shortcut mutes");
        s.mic.toggleMuted();
        check(!s.mic.isMuted() && s.said.last() == QLatin1String("live"), "and unmutes");
        s.mic.finish();
        s.mic.finish();
        check(s_Asked.last() == QLatin1String("MICEND") && s.asked("MICEND") == 1, "ends with one MICEND");
        const int said = s.said.size();
        s.mic.toggleMuted();
        s.go(50, QString::fromLatin1(""));
        check(s.said.size() == said && s.asked("MICSTART") == 1, "and nothing wakes it after");
    }
    {
        Stream s({ QStringLiteral("yes") }, true);
        s.go(200);
        check(s.mic.isMuted() && s.said == QStringList(QStringLiteral("muted")), "muted before a reconnect, muted after");
        s.mic.finish();
    }
    {
        Stream s({ QStringLiteral("ERR_NO_STREAM"), QString(), QStringLiteral("yes") });
        s.go(4400);
        check(s.asked("MICSTART") == 3 && s.said.value(0) == QLatin1String("live"), "too early, then silence: asked again every 2 s, without a word");
        s.mic.finish();
    }
    {
        Stream s({ QStringLiteral("ERR_NO_STREAM"), QStringLiteral("yes") });
        s.go(100);
        s.mic.toggleMuted();
        check(s.mic.isMuted() && s.mic.status() == MicShare::Starting && s.said == QStringList(QStringLiteral("muted")),
              "muted while still connecting: taken, and said");
        s.go(2400);
        check(s.mic.status() == MicShare::Muted && !s.said.contains(QStringLiteral("live")), "and it opens muted, never heard");
        s.mic.finish();
    }
    {
        Stream s({ QStringLiteral("ERR_NO_STREAM"), QStringLiteral("yes") }, true);
        s.go(100);
        s.mic.toggleMuted();
        check(!s.mic.isMuted() && s.said.isEmpty(), "unmuted while connecting: nothing said before it is on");
        s.go(2400);
        check(s.mic.status() == MicShare::On && s.said.value(0) == QLatin1String("live"), "then on");
        s.mic.finish();
    }
    const QList<QPair<QString, QString>> refusals = {
        { QStringLiteral("ERR_NOT_ALLOWED"), QStringLiteral("Off in StreamTweak on FOGGY") },
        { QStringLiteral("ERR_NO_DEVICE"), QStringLiteral("Set it up in StreamTweak on FOGGY") },
        { QStringLiteral("ERR_BUSY"), QStringLiteral("Another device is using it on FOGGY") },
        { QStringLiteral("ERR_UNAUTHORIZED"), QStringLiteral("This device is not approved on FOGGY") },
        { QStringLiteral("ERR_PORT"), QStringLiteral("UDP port 47997 is taken on FOGGY") },
        { QStringLiteral("ERR"), QStringLiteral("Needs StreamTweak 10.8.0 on FOGGY") },
    };
    for (const auto& r : refusals) {
        Stream s({ r.first });
        s.go(100);
        const bool host = r.first != QLatin1String("ERR_BUSY") && r.first != QLatin1String("ERR_PORT");
        check(s.mic.status() == MicShare::Failed && !s.mic.reason().isEmpty() && s.mic.needsHost() == host,
              qPrintable(r.first + QStringLiteral(" on the tile: why, and whether trying again can help")));
        check(s.said == QStringList(r.second) && !s.mic.isMuted(), qPrintable(r.first + QStringLiteral(" is said once, and why")));
        s.mic.finish();
        check(s.asked("MICEND") == 0, "  nothing to end");
    }
    {
        Stream s({ QStringLiteral("ERR_BUSY"), QStringLiteral("yes") });
        s.go(100);
        s.mic.toggleMuted();
        check(s.mic.status() == MicShare::Starting, "asking again is not a failure");
        s.go(100);
        check(s.mic.status() == MicShare::On, "then on");
        check(s.said.contains(QStringLiteral("live")) && !s.mic.isMuted(), "the shortcut asks again for one that could not start, unmuted");
        s.mic.finish();
    }
    for (const char* bad : { "{}", "{\"v\":2}", "{\"v\":1,\"port\":47997,\"sid\":\"00000001\",\"key\":\"AAAA\",\"rate\":24000,\"frame_ms\":10}" }) {
        Stream s({ QString::fromLatin1(bad) });
        s.go(50);
        check(!s.said.contains(QStringLiteral("live")) && s.asked("MICEND") == 1, "an answer that cannot be used is given back");
        s.mic.finish();
    }
    {
        Stream s({ QStringLiteral("yes") });
        s.go(2500, QString::fromLatin1(""));
        check(s.asked("MICSTART") == 1, "STATS from before the start change nothing");
        s.go(1000, sid());
        check(s.asked("MICSTART") == 1, "nor those that name our session");
        s.go(700, QStringLiteral("ffffffff"));
        check(s.said.last() == QLatin1String("Another device is using it on FOGGY") && s.asked("MICSTART") == 1, "taken over: said, and not fought over");
        s.go(1500, QStringLiteral("ffffffff"));
        check(s.asked("MICSTART") == 1, "  nor later");
        s.mic.finish();
        check(s.asked("MICEND") == 0, "  and the other's microphone is not ended");
    }
    {
        Stream s({ QStringLiteral("yes") });
        s.go(100);
        s.mic.toggleMuted();
        s.go(3700, QString::fromLatin1(""));
        check(s.asked("MICSTART") == 2 && s.mic.isMuted() && s.said.last() == QLatin1String("muted"), "StreamTweak restarted: taken up again, still muted");
        s.mic.finish();
    }
    }
    if (part(2)) {
    {
        Stream s({ QStringLiteral("yes") });
        s.go(300, sid());
        s.mic.onHostRefused();
        check(s.mic.status() == MicShare::Failed && s.mic.needsHost() && s.said.last() == QLatin1String("This device is not approved on FOGGY"),
              "approval taken back: closed at the first refusal, and said");
        const int said = s.said.size();
        for (int i = 0; i < 5; i++) {
            s.go(100);
            s.mic.onHostRefused();
        }
        check(s.asked("MICSTART") == 1 && s.said.size() == said, "  once, and never asked for again by itself");
        s.mic.toggleMuted();
        s.go(200);
        check(s.asked("MICSTART") == 2 && s.mic.status() == MicShare::On, "  the shortcut asks for it again");
        s.mic.toggleMuted();
        s.mic.onHostRefused();
        s.mic.toggleMuted();
        s.go(200);
        check(s.mic.status() == MicShare::Muted, "  and one that was muted comes back muted");
        s.mic.onHostRefused();
        s.mic.finish();
        check(s.asked("MICEND") == 0, "  nothing to end on a host that refuses");
    }
    {
        Stream s({ QStringLiteral("yes") });
        s.go(300, sid());
        s.go(7000);
        check(s.mic.status() == MicShare::On, "seven seconds without an answer: nothing happens");
        s.go(300, sid());
        s.go(7000);
        check(s.mic.status() == MicShare::On && s.asked("MICSTART") == 1, "  and one answer starts the count again");
        s.go(3600);
        check(s.mic.status() == MicShare::Starting && s.said.last() == QLatin1String("StreamTweak is not reachable on FOGGY"),
              "ten without one: closed, and said");
        const int said = s.said.size();
        s.go(3000);
        check(s.asked("MICSTART") == 1 && s.said.size() == said, "  once, and nothing opens it meanwhile");
        s.go(300, sid());
        check(s.asked("MICSTART") == 2 && s.mic.status() == MicShare::On, "it answers, even naming the old session: a new MICSTART, and on");
        s.mic.finish();
        check(s.asked("MICEND") == 1, "  one MICEND");
    }
    }
    if (part(3)) {
    {
        Stream s({ QStringLiteral("yes") });
        s.go(10600);
        s.mic.toggleMuted();
        check(s.mic.isMuted() && s.said.last() == QLatin1String("muted"), "muted while StreamTweak does not answer: taken");
        s.go(300, QString::fromLatin1(""));     // it was restarted
        check(s.mic.status() == MicShare::Muted && s.asked("MICSTART") == 2, "  and it comes back muted");
        s.mic.finish();
    }
    {
        Stream s({ QStringLiteral("yes") });
        s.go(10600);
        s.mic.onHostRefused();
        check(s.mic.status() == MicShare::Failed, "it answers, and refuses: that is what is said");
        s.mic.finish();
    }
    {
        Stream s({ QStringLiteral("yes") });
        s.go(10600);
        s.mic.finish();
        check(s.asked("MICEND") == 1 && s.asked("MICSTART") == 1, "over while it does not answer: the host is still told, once");
    }
    {
        Stream s({ QStringLiteral("yes") });
        s.go(200);
        s.mic.stopCapture();
        check(s.asked("MICEND") == 0, "the end of a stream: the capture first, without a word to the host");
        s.mic.finish();
        s.mic.finish();
        check(s.asked("MICEND") == 1, "  then one MICEND");
    }
    {
        Stream s({ QStringLiteral("yes") });    // the answer is on its way
        s.mic.stopCapture();
        s.go(200);
        check(s.said.isEmpty(), "accepted after the end: nothing opens");
        s.mic.finish();
        check(s.asked("MICEND") == 1, "  and the host is told");
    }
    }
    if (part(4)) {
    // ── Refused while a MICSTART is on its way ──────────────────────────────
    // Every answer is delivered by hand, and what an opened microphone would send is listened for.
    const QString notApproved = QStringLiteral("This device is not approved on FOGGY");
    QUdpSocket ear;
    ear.bind(QHostAddress::LocalHost, 0);
    s_Port = ear.localPort();
    s_Hold = true;
    const auto packets = [&ear]() {
        QCoreApplication::processEvents();
        int n = 0;
        for (; ear.hasPendingDatagrams(); n++) {
            QByteArray b(static_cast<int>(ear.pendingDatagramSize()), 0);
            ear.readDatagram(b.data(), b.size());
        }
        return n;
    };
    {
        s_Held.clear();
        Stream s({ QStringLiteral("yes") });
        s.mic.onHostRefused();
        check(s.mic.status() == MicShare::Failed && s.said == QStringList(notApproved), "refused before the answer to MICSTART: failed at once, and said");
        deliver(0);
        s.go(400);
        s.mic.onHostRefused();
        check(s.mic.status() == MicShare::Failed && s.said == QStringList(notApproved) && packets() == 0,
              "  the old yes opens nothing: not a word more, not one packet");
        s.mic.finish();
        check(s.asked("MICSTART") == 1 && s.asked("MICEND") == 0, "  and the host is not asked for anything else");
    }
    {
        s_Held.clear();
        Stream s({ QStringLiteral("yes") });
        deliver(0);
        check(s.mic.status() == MicShare::On, "the yes first");
        s.mic.onHostRefused();
        check(s.mic.status() == MicShare::Failed && s.said.last() == notApproved, "  then the refusal: closed");
        s.go(300);
        packets();
        s.go(1300);
        check(packets() == 0, "  and silent from there");
        s.mic.finish();
    }
    {
        s_Held.clear();
        Stream s({ QStringLiteral("ERR_NO_STREAM"), QStringLiteral("yes") });
        deliver(0);
        s.mic.onHostRefused();
        check(s.mic.status() == MicShare::Failed && s.said == QStringList(notApproved), "refused while waiting to ask again: failed, and said");
        s.go(2400);
        check(s.asked("MICSTART") == 1 && s.said.size() == 1, "  and it is not asked again");
        s.mic.finish();
    }
    for (bool oldFirst : { true, false }) {
        printf("      asked again by hand, the %s answer first\n", oldFirst ? "old" : "new");
        s_Held.clear();
        Stream s({ QStringLiteral("yes") }, true);
        s.mic.onHostRefused();
        s.mic.toggleMuted();
        check(s.asked("MICSTART") == 2 && s.mic.status() == MicShare::Starting && s.mic.isMuted(), "  a new MICSTART, without waiting for the old one, still muted");
        if (oldFirst) {
            deliver(0);
            check(s.mic.status() == MicShare::Starting, "  the old yes opens nothing");
            s.mic.onHostSession(sid());
            s.go(50);
            check(s.asked("MICSTART") == 2, "  nor lets another be asked for over the one on its way");
            deliver(1);
        }
        else {
            deliver(1);
            deliver(0);
        }
        check(s.mic.status() == MicShare::Muted, "  the new one does");
        s.go(200);
        s.mic.onHostSession(sid());
        check(s.mic.status() == MicShare::Muted && s.asked("MICEND") == 0, "  and goes on: nothing ended it");
        s.mic.finish();
        check(s.asked("MICEND") == 1, "  one MICEND, at the end");
    }
    {
        s_Held.clear();
        Stream s({ QStringLiteral("{}"), QStringLiteral("ERR_BUSY"), QStringLiteral("yes") });
        s.mic.onHostRefused();
        s.mic.toggleMuted();
        s.mic.onHostRefused();
        s.mic.toggleMuted();
        const int said = s.said.size();
        deliver(0);
        deliver(1);
        check(s.mic.status() == MicShare::Starting && s.said.size() == said && s.asked("MICEND") == 0,
              "old answers that cannot be used, or say no, neither fail the new one nor end it");
        deliver(2);
        check(s.mic.status() == MicShare::On, "  which opens");
        s.mic.finish();
    }
    {
        s_Held.clear();
        Stream s({ QStringLiteral("yes") });
        s.mic.onHostRefused();
        s.mic.toggleMuted();
        s.mic.finish();
        deliver(0);
        deliver(1);
        check(s.mic.status() != MicShare::On && s.asked("MICEND") == 1, "over with both on their way: one MICEND, and nothing opens");
    }
    {
        // As in a stream: the real poller says it, and the yes prepared before comes after.
        s_Held.clear();
        packets();
        s_Stats = QStringLiteral("ERR_UNAUTHORIZED");
        Stream s({ QStringLiteral("yes") });
        HostMetricsPoller poller(QStringLiteral("127.0.0.1"));
        int refused = 0;
        QObject::connect(&poller, &HostMetricsPoller::hostRefused, &s.mic, &MicShare::onHostRefused);
        QObject::connect(&poller, &HostMetricsPoller::hostRefused, [&]() { refused++; });
        poller.start();
        for (int i = 0; i < 30 && refused == 0; i++)
            s.go(100);
        check(refused == 1 && s.mic.status() == MicShare::Failed, "STATS refused first, by the real poller: failed at the first one");
        deliver(0);
        for (int i = 0; i < 30 && refused < 2; i++)
            s.go(100);
        check(s.said == QStringList(notApproved) && packets() == 0, "  the yes that comes after is never live");
        poller.stop();
        s.mic.finish();
    }
    s_Hold = false;
    {
        HostMetricsPoller poller(QStringLiteral("127.0.0.1"));
        int refused = 0;
        QStringList mic;
        QList<qint64> clip;
        QObject::connect(&poller, &HostMetricsPoller::hostRefused, [&]() { refused++; });
        QObject::connect(&poller, &HostMetricsPoller::hostMicSession, [&](const QString& x) { mic << x; });
        QObject::connect(&poller, &HostMetricsPoller::hostClipboardSeq, [&](qint64 x) { clip << x; });
        const auto wait = [](int ms) {
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < ms) {
                QCoreApplication::processEvents();
                QThread::msleep(5);
            }
        };
        s_Stats = QStringLiteral("{\"cpu\":12,\"clip\":5,\"mic\":\"00000001\"}");
        poller.start();
        wait(1300);
        check(mic == QStringList(QStringLiteral("00000001")) && refused == 0 && poller.latestMetrics().cpu == 12, "STATS: the session, and no refusal");
        s_Stats = QStringLiteral("ERR_UNAUTHORIZED");
        wait(1000);
        check(refused == 1 && mic.size() == 1 && clip.size() == 1, "STATS refused: said, and nothing else is");
        check(poller.latestMetrics().cpu == 12 && poller.hostAnswers(), "  the figures grow old as before");
        s_Stats.clear();
        wait(1000);
        check(refused == 1, "no answer is not a refusal");
        poller.stop();
    }
    }
    if (part(5)) {
    // ── Why it was not heard (9.5.1) ────────────────────────────────────────
    // The host's 30 s are four here. Each run has its own message, whole.
    MicShare::s_HostIdleMs = 4000;
    QString last;
    const auto hear = [&last](Stream& s) { QObject::connect(&s.mic, &MicShare::problem, [&last](const QString& t) { last = t; }); };
    // One session as a host that hears nothing makes it: named in STATS, then closed.
    const auto unheard = [](Stream& s) { s.go(4000, sid()); s.go(450, QString::fromLatin1("")); };
    {
        Stream s({ QStringLiteral("yes") });
        hear(s);
        for (int i = 0; i < 3; i++)
            unheard(s);
        check(s.asked("MICSTART") == 4 && s.mic.status() == MicShare::On, "UDP never arrives: taken up again three times, as before");
        check(s.said.count(QStringLiteral("live")) == 1, "  and said to be on only once");
        unheard(s);
        check(s.mic.status() == MicShare::Failed && s.mic.reason() == QLatin1String("Connection interrupted") && !s.mic.needsHost(),
              "  then the tile says it was interrupted, and that it can be tried again");
        check(last == QLatin1String("Microphone connection interrupted\nCheck the network and firewall on FOGGY"), "  the notice says what to check, and blames nothing");
        const int said = s.said.size();
        s.go(3000, QString::fromLatin1(""));
        check(s.asked("MICSTART") == 4 && s.said.size() == said, "  once, and it is not asked for again by itself");
        s.mic.toggleMuted();
        s.go(300);
        check(s.mic.status() == MicShare::On && s.said.contains(QStringLiteral("live")) && s.asked("MICSTART") == 5, "  by hand it is, and that one is said");
        s.mic.finish();
    }
    {
        // Three times nothing is heard, then sharing is switched off there: the host's own word.
        Stream s({ QStringLiteral("yes"), QStringLiteral("yes"), QStringLiteral("ERR_NOT_ALLOWED") });
        hear(s);
        unheard(s);
        unheard(s);
        check(last == QLatin1String("Microphone not shared\nOff in StreamTweak on FOGGY"), "a reason the host gives wins over what it looks like");
        s.mic.finish();
    }
    }
    if (part(6)) {
    MicShare::s_HostIdleMs = 30000;
    QString last;
    const auto hear = [&last](Stream& s) { QObject::connect(&s.mic, &MicShare::problem, [&last](const QString& t) { last = t; }); };
    {
        Stream s({ QStringLiteral("yes") });
        hear(s);
        for (int i = 0; i < 4; i++)
            s.go(3600, QString::fromLatin1(""));
        check(s.mic.status() == MicShare::Failed && last == QLatin1String("Microphone not shared\nStreamTweak on FOGGY closed it"),
              "closed at once, time after time: the host closed it, and no word of firewalls");
        s.mic.finish();
    }
    }
    if (part(7)) {
    for (const auto& c : { QStringList({ QString(), QStringLiteral("Not reachable"), QStringLiteral("StreamTweak is not reachable on FOGGY") }),
                           QStringList({ QStringLiteral("ERR_NO_STREAM"), QStringLiteral("No stream seen there"), QStringLiteral("StreamTweak on FOGGY does not see this stream") }) }) {
        Stream s({ c[0] });
        s.go(19000);
        check(s.asked("MICSTART") == 10 && s.mic.status() == MicShare::Failed && s.mic.reason() == c[1] && s.said == QStringList(c[2]),
              qPrintable((c[0].isEmpty() ? QStringLiteral("no answer") : c[0]) + QStringLiteral(" ten times: said once, and as what it is")));
        s.mic.finish();
    }
    }
    printf("\n%d failed\n", s_Failed);
    return s_Failed ? 1 : 0;
}
