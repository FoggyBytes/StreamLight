#include "computermodel.h"
#include "backend/boxartmanager.h"
#include "backend/gameart.h"
#include "backend/linkspeed.h"
#include "backend/linkmatcher.h"
#include "../TailscaleManager.h"
#include "backend/huesyncclient.h"
#include "backend/signinlaunch.h"
#include "settings/appsettings.h"
#include "settings/playtime.h"
#include "settings/streamingpreferences.h"
#include "settings/theme.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QFileInfo>
#include <QDateTime>
#include <QSettings>
#include <QSysInfo>

#include <algorithm>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

ComputerModel::ComputerModel(QObject* object)
    : QAbstractListModel(object)
{
    m_LibraryJobTimer.setInterval(2000);
    connect(&m_LibraryJobTimer, &QTimer::timeout, this, &ComputerModel::pollLibraryJobs);
    m_HueWatchTimer.setInterval(20000);
    connect(&m_HueWatchTimer, &QTimer::timeout, this, &ComputerModel::watchHueLights);
    m_HueWatchTimer.start();
    // 9.2.1: the first look 5 s after the start, not 20 — the lights are taken when StreamLight opens.
    QTimer::singleShot(5000, this, &ComputerModel::watchHueLights);
    connect(&m_BoxArtManager, &BoxArtManager::boxArtLoadComplete, this,
            [this](NvComputer* computer, NvApp, QUrl) {
                int index = m_Computers.indexOf(computer);
                if (index >= 0)
                    emit libraryCoverReady(index);
            });
}

void ComputerModel::initialize(ComputerManager* computerManager)
{
    m_ComputerManager = computerManager;
    connect(m_ComputerManager, &ComputerManager::computerStateChanged,
            this, &ComputerModel::handleComputerStateChanged);
    connect(m_ComputerManager, &ComputerManager::pairingCompleted,
            this, &ComputerModel::handlePairingCompleted);

    m_Computers = m_ComputerManager->getComputers();
    bumpLayoutRevision();

    // Each theme has its own picture per host (13/10/2026): when the theme in force flips,
    // every card has to fetch the other one.
    m_StageLight = Theme::get()->light();
    connect(Theme::get(), &Theme::changed, this, [this]() {
        const bool l = Theme::get()->light();
        if (l == m_StageLight) return;
        m_StageLight = l;
        if (!m_Computers.isEmpty()) {
            emit dataChanged(createIndex(0, 0), createIndex(m_Computers.count() - 1, 0), { StageImageRole });
        }
    });
}

void ComputerModel::bumpLayoutRevision()
{
    m_LayoutRevision++;
    emit layoutRevisionChanged();
}

QString ComputerModel::uuidAt(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return QString();

    QReadLocker lock(&m_Computers[computerIndex]->lock);
    return m_Computers[computerIndex]->uuid;
}

int ComputerModel::indexOfUuid(const QString& uuid) const
{
    if (uuid.isEmpty())
        return -1;

    for (int i = 0; i < m_Computers.count(); i++) {
        QReadLocker lock(&m_Computers[i]->lock);
        if (m_Computers[i]->uuid == uuid)
            return i;
    }
    return -1;
}

QVariant ComputerModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) {
        return QVariant();
    }

    Q_ASSERT(index.row() < m_Computers.count());

    NvComputer* computer = m_Computers[index.row()];
    QReadLocker lock(&computer->lock);

    switch (role) {
    case NameRole:
        return computer->name;
    case OnlineRole:
        return computer->state == NvComputer::CS_ONLINE;
    case PairedRole:
        return computer->pairState == NvComputer::PS_PAIRED;
    case BusyRole:
        return computer->currentGameId != 0;
    case WakeableRole:
        return !computer->macAddress.isEmpty() || !computer->wakeMacAddress.isEmpty();
    case StatusUnknownRole:
        return computer->state == NvComputer::CS_UNKNOWN;
    case AddressRole: {
        // Prefer the currently active address (selected at runtime), then fall
        // back through the known addresses. Return an empty string if nothing
        // is known yet — QML displays "N/A" in that case.
        QString addr = computer->activeAddress.address();
        if (!addr.isEmpty()) return addr;
        addr = computer->localAddress.address();
        if (!addr.isEmpty()) return addr;
        addr = computer->remoteAddress.address();
        if (!addr.isEmpty()) return addr;
        addr = computer->manualAddress.address();
        if (!addr.isEmpty()) return addr;
        addr = computer->ipv6Address.address();
        return addr;
    }
    case GpuModelRole:
        return computer->gpuModel;
    case IsTailscaleCloneRole:
        return computer->aliasSuffix == QStringLiteral("tailscale");
    case PhysicalAddressRole:
        // The host's LAN endpoint (kept even when currently reached via Tailscale).
        return computer->localAddress.address();
    case TailscaleAddressRole:
        return computer->tailscaleAddress.address();
    case HasTailscaleRole:
        return !computer->tailscaleAddress.isNull();
    case TailscaleActiveRole:
        // True when the host is currently reached only through Tailscale (LAN down).
        return !computer->tailscaleAddress.isNull() &&
               computer->activeAddress == computer->tailscaleAddress;
    case ProfileCountRole:
        return HostProfileManager::get()->count(computer->uuid);
    case ActiveProfileSlotRole:
        return HostProfileManager::get()->active(computer->uuid);
    case ActiveProfileNameRole: {
        int a = HostProfileManager::get()->active(computer->uuid);
        return a >= 0 ? HostProfileManager::get()->name(computer->uuid, a) : QString();
    }
    case StageImageRole:
        // The theme in force's picture; Light falls back to Dark's until it has one of its own.
        return Theme::get()->light() && computer->stageImageLightSet ? computer->stageImagePathLight
                                                                     : computer->stageImagePath;
    case HomeDimRole:
        // -1 is "never set" — every host saved before 9.0.0 — and reads as the default.
        return computer->homeDim >= 0 ? qBound(0, computer->homeDim, int(HomeDimMax)) : HomeDimDefault;
    case ShowLastPlayedRole:
        return computer->showLastPlayed;
    case StreamTweakEnabledRole:
        return computer->streamTweakEnabled;
    case AsleepRole:
        return computer->heldAsleep;
    case PyroWaveTestRole:
        return !(computer->serverCodecModeSupport & SCM_PYROWAVE) ? 0 : computer->pyrowaveTestable ? 2 : 1;
    case ServerRestartRole: {
        auto job = m_LibraryJobs.constFind(computer->uuid);
        if (job == m_LibraryJobs.constEnd()) return QString();
        static const QStringList kDown = { QStringLiteral("stopping"), QStringLiteral("starting"), QStringLiteral("waiting") };
        return kDown.contains(job->phase) ? (job->server.isEmpty() ? tr("the streaming server") : job->server) : QString();
    }
    case DesktopNameRole: {
        // "Desktop" first, as AppModel::indexOfDesktop() picks the entry to launch.
        QString fallback;
        for (const NvApp& app : computer->appList) {
            if (app.name.compare(QLatin1String("Desktop"), Qt::CaseInsensitive) == 0) return app.name;
            if (fallback.isEmpty() && isDesktopName(app.name)) fallback = app.name;
        }
        return fallback;
    }
    case DetailsRole: {
        QString state, pairState;

        switch (computer->state) {
        case NvComputer::CS_ONLINE:
            state = tr("Online");
            break;
        case NvComputer::CS_OFFLINE:
            state = tr("Offline");
            break;
        default:
            state = tr("Unknown");
            break;
        }

        switch (computer->pairState) {
        case NvComputer::PS_PAIRED:
            pairState = tr("Paired");
            break;
        case NvComputer::PS_NOT_PAIRED:
            pairState = tr("Unpaired");
            break;
        default:
            pairState = tr("Unknown");
            break;
        }

        return tr("Name: %1").arg(computer->name) + '\n' +
               tr("Status: %1").arg(state) + '\n' +
               tr("Active Address: %1").arg(computer->activeAddress.toString()) + '\n' +
               tr("UUID: %1").arg(computer->uuid) + '\n' +
               tr("Local Address: %1").arg(computer->localAddress.toString()) + '\n' +
               tr("Remote Address: %1").arg(computer->remoteAddress.toString()) + '\n' +
               tr("IPv6 Address: %1").arg(computer->ipv6Address.toString()) + '\n' +
               tr("Manual Address: %1").arg(computer->manualAddress.toString()) + '\n' +
               tr("MAC Address: %1").arg(computer->macAddress.isEmpty() ? tr("Unknown") : QString(computer->macAddress.toHex(':'))) + '\n' +
               (computer->wakeMacAddress.isEmpty() ? QString()
                    : tr("Also wakes with: %1").arg(QString(computer->wakeMacAddress.toHex(':'))) + '\n') +
               tr("Pair State: %1").arg(pairState) + '\n' +
               tr("Running Game ID: %1").arg(computer->state == NvComputer::CS_ONLINE ? QString::number(computer->currentGameId) : tr("Unknown")) + '\n' +
               tr("HTTPS Port: %1").arg(computer->state == NvComputer::CS_ONLINE ? QString::number(computer->activeHttpsPort) : tr("Unknown"));
    }
    default:
        return QVariant();
    }
}

int ComputerModel::rowCount(const QModelIndex& parent) const
{
    // We should not return a count for valid index values,
    // only the parent (which will not have a "valid" index).
    if (parent.isValid()) {
        return 0;
    }

    return m_Computers.count();
}

QHash<int, QByteArray> ComputerModel::roleNames() const
{
    QHash<int, QByteArray> names;

    names[NameRole] = "name";
    names[OnlineRole] = "online";
    names[PairedRole] = "paired";
    names[BusyRole] = "busy";
    names[WakeableRole] = "wakeable";
    names[StatusUnknownRole] = "statusUnknown";
    names[DetailsRole] = "details";
    names[AddressRole] = "address";
    names[GpuModelRole] = "gpuModel";
    names[IsTailscaleCloneRole] = "isTailscaleClone";
    names[PhysicalAddressRole] = "physicalAddress";
    names[TailscaleAddressRole] = "tailscaleAddress";
    names[HasTailscaleRole] = "hasTailscale";
    names[TailscaleActiveRole] = "tailscaleActive";
    names[ProfileCountRole] = "profileCount";
    names[ActiveProfileSlotRole] = "activeProfileSlot";
    names[ActiveProfileNameRole] = "activeProfileName";
    names[StageImageRole] = "stageImage";
    names[HomeDimRole] = "homeDim";
    names[ShowLastPlayedRole] = "showLastPlayed";
    names[StreamTweakEnabledRole] = "streamTweakEnabled";
    names[AsleepRole] = "asleep";
    names[PyroWaveTestRole] = "pyroWaveTest";
    names[ServerRestartRole] = "serverRestart";
    names[DesktopNameRole] = "desktopName";

    return names;
}

Session* ComputerModel::createSessionForCurrentGame(int computerIndex)
{
    Q_ASSERT(computerIndex < m_Computers.count());

    NvComputer* computer = m_Computers[computerIndex];

    // We must currently be streaming a game to use this function
    Q_ASSERT(computer->currentGameId != 0);

    for (NvApp& app : computer->appList) {
        if (app.id == computer->currentGameId) {
            StreamingPreferences* prefs = AppSettingsManager::get()->buildPrefs(
                StreamingPreferences::get(), computer->uuid, app.id);
            Session* session = new Session(computer, app, prefs);
            prefs->setParent(session);
            return session;
        }
    }

    // We have a current running app but it's not in our app list
    Q_ASSERT(false);
    return nullptr;
}

void ComputerModel::deleteComputer(int computerIndex)
{
    Q_ASSERT(computerIndex < m_Computers.count());

    beginRemoveRows(QModelIndex(), computerIndex, computerIndex);

    // m_Computer[computerIndex] will be deleted by this call
    m_ComputerManager->deleteHost(m_Computers[computerIndex]);

    // Remove the now invalid item
    m_Computers.removeAt(computerIndex);

    endRemoveRows();
    bumpLayoutRevision();
}

/*
 * ⚠️ The result of wake() used to go straight in the bin, and the wake dialog paid for it.
 *
 * NvComputer::wake() already answers a real question — did at least one datagram leave this
 * machine? — and it can say no for reasons the user can act on: no MAC address stored for
 * this host, every send refused. It is also not instant: a host saved by NAME goes through a
 * blocking QHostInfo::fromName() in the middle of the address sweep. With the answer thrown
 * away, a host with no MAC sat under a spinner for the full two-and-a-half minute give-up.
 *
 * Reported the same way the connection test does it — QObject + queued signal back to the
 * GUI thread — because run() is on a thread-pool thread and nothing here may touch the UI.
 */
class DeferredWakeHostTask : public QObject, public QRunnable
{
    Q_OBJECT
public:
    DeferredWakeHostTask(NvComputer* computer, const QString& uuid)
        : m_Computer(computer), m_Uuid(uuid) {}

    void run()
    {
        emit wakeCompleted(m_Uuid, m_Computer->wake());
    }

signals:
    void wakeCompleted(const QString& uuid, bool sent);

private:
    NvComputer* m_Computer;
    QString m_Uuid;
};

void ComputerModel::wakeComputer(int computerIndex)
{
    Q_ASSERT(computerIndex < m_Computers.count());

    // Wake is the one way back from heldAsleep: polling and the bridge resume with it, so the
    // wake flow sees the host come online. If someone else already woke it, the magic packet
    // lands on an awake NIC and does nothing, and the next poll finds it online.
    const QString uuid = uuidAt(computerIndex);
    m_ComputerManager->setHeldAsleep(uuid, false);

    // Answered with the row the host has when the packet is away, not the one it had when it
    // was asked for: see layoutRevision.
    DeferredWakeHostTask* wakeTask = new DeferredWakeHostTask(m_Computers[computerIndex], uuid);
    QObject::connect(wakeTask, &DeferredWakeHostTask::wakeCompleted, this,
                     [this](const QString& uuid, bool sent) {
                         const int idx = indexOfUuid(uuid);
                         if (idx >= 0)
                             emit wakeCompleted(idx, sent);
                     });
    QThreadPool::globalInstance()->start(wakeTask);
}

void ComputerModel::renameComputer(int computerIndex, QString name)
{
    Q_ASSERT(computerIndex < m_Computers.count());

    m_ComputerManager->renameHost(m_Computers[computerIndex], name);
}

QString ComputerModel::generatePinString()
{
    return m_ComputerManager->generatePinString();
}

class DeferredTestConnectionTask : public QObject, public QRunnable
{
    Q_OBJECT
public:
    void run()
    {
        unsigned int portTestResult = LiTestClientConnectivity("qt.conntest.moonlight-stream.org", 443, ML_PORT_FLAG_ALL);
        if (portTestResult == ML_TEST_RESULT_INCONCLUSIVE) {
            emit connectionTestCompleted(-1, QString());
        }
        else {
            char blockedPorts[512];
            LiStringifyPortFlags(portTestResult, "\n", blockedPorts, sizeof(blockedPorts));
            emit connectionTestCompleted(portTestResult, QString(blockedPorts));
        }
    }

signals:
    void connectionTestCompleted(int result, QString blockedPorts);
};

void ComputerModel::testConnectionForComputer(int)
{
    DeferredTestConnectionTask* testConnectionTask = new DeferredTestConnectionTask();
    QObject::connect(testConnectionTask, &DeferredTestConnectionTask::connectionTestCompleted,
                     this, &ComputerModel::connectionTestCompleted);
    QThreadPool::globalInstance()->start(testConnectionTask);
}

void ComputerModel::pairComputer(int computerIndex, QString pin)
{
    Q_ASSERT(computerIndex < m_Computers.count());

    m_ComputerManager->pairHost(m_Computers[computerIndex], pin);
}

void ComputerModel::handlePairingCompleted(NvComputer* computer, QString error)
{
    emit pairingCompleted(error.isEmpty() ? QVariant() : error);

    if (!error.isEmpty() || computer == nullptr) {
        return;
    }

    // After pairing, learn the host's Tailscale endpoint (if StreamTweak reports one)
    // and record it on the host itself — the unified tile, no separate clone.
    refreshTailscale(m_Computers.indexOf(computer));
}

QVariantMap ComputerModel::probeLocalLink(int computerIndex)
{
    QVariantMap out;
    out[QStringLiteral("usable")] = false;
    out[QStringLiteral("mbps")]   = 0;

    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return out;

    NvComputer* computer = m_Computers[computerIndex];
    QString name, address;
    {
        QReadLocker lock(&computer->lock);
        name    = computer->name;
        address = computer->activeAddress.address();
    }
    if (address.isEmpty()) return out;

    LinkSpeed::Info info = LinkSpeed::probeForHost(QHostAddress(address));

    static const char* const kStatus[] = { "wired", "wireless", "virtual", "nolinkspeed", "unavailable" };
    out[QStringLiteral("status")]  = QString::fromLatin1(kStatus[static_cast<int>(info.status)]);
    out[QStringLiteral("mbps")]    = static_cast<qulonglong>(info.mbps);
    out[QStringLiteral("adapter")] = info.adapterName;
    out[QStringLiteral("reason")]  = info.reason;
    out[QStringLiteral("usable")]  = info.usable();

    // Logged on every probe: this is the number the whole host-matching feature rests on,
    // and it changes with the dock, the cable and the network the handheld is on.
    qInfo() << "Local link to" << name << "via" << address << "→"
            << (info.usable() ? QString::number(info.mbps) + " Mbps" : QStringLiteral("unusable"))
            << "[" << out[QStringLiteral("status")].toString() << "]"
            << "adapter:" << (info.adapterName.isEmpty() ? QStringLiteral("(none)") : info.adapterName)
            << (info.reason.isEmpty() ? QString() : "— " + info.reason);

    return out;
}

bool ComputerModel::requestHostNetInfo(int computerIndex)
{
    // ⚠️ Every bridge call in this class carries this guard, and it is the safety net rather
    // than the primary gate: the probe timers and the feature UI are already bound to the
    // role, so nothing should reach here with the switch off. It exists because "should" is
    // not "cannot" — a path added later would otherwise talk to a host the user has opted
    // out of, silently. streamTweakEnabled() returns false for an out-of-range index too,
    // so the failure direction is always "off".
    //
    // probeStreamTweakPresence() is the single deliberate exception; see its declaration.
    //
    // bridgeAllowed() is streamTweakEnabled() AND not held asleep (6.2.0): a host this client
    // put to sleep gets no bridge request either, because a TCP connection is what wakes it.
    //
    // Where a caller is waiting on a signal, the guard emits the same "nothing" answer the
    // empty-address path emits. Returning silently would hang the waiter.
    if (!bridgeAllowed(computerIndex)) return false;

    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return false;

    NvComputer* computer = m_Computers[computerIndex];
    QString address, uuid;
    {
        QReadLocker lock(&computer->lock);
        address = computer->activeAddress.address();
        uuid = computer->uuid;
    }
    if (address.isEmpty()) return false;

    // ⚠️ Every reply in this file names its host by uuid and looks the row up again when it
    // lands (6.3.1). The request went out with a row number, and the rows can move in the
    // seconds before the answer: a reply delivered on the old number is a reply about the
    // wrong host. See layoutRevision.
    m_streamTweakBridge.requestNetInfo(address, [this, uuid](const QString& reply) {
        const int computerIndex = indexOfUuid(uuid);
        if (computerIndex < 0) return;
        if (reply.startsWith(QStringLiteral("ERR_UNAUTHORIZED"))) {
            // 8.8.2: the same answer requestStreamTweakStatus() gives to a lost authorization.
            // On a host that answers NETINFO the Home no longer asks STATUS as well, so the
            // revocation has to be noticed here: hide the NIC line and ask the access state
            // again, which brings the PIN and approval flow back.
            emit streamTweakStatusReceived(computerIndex, QString());
            reauthAfterRejection(computerIndex, uuid);
        }
        QVariantMap out;
        if (!reply.isEmpty() && !reply.startsWith(QStringLiteral("ERR"))) {
            QJsonDocument doc = QJsonDocument::fromJson(reply.toUtf8());
            if (doc.isObject()) {
                QJsonObject o = doc.object();
                out[QStringLiteral("allowsLinkControl")] =
                    o.value(QStringLiteral("allow_client_control")).toBool();
                out[QStringLiteral("currentMbps")] =
                    static_cast<qulonglong>(o.value(QStringLiteral("current_mbps")).toDouble());
                // Needed to follow a restore to completion: "switched" is true for as long as
                // the link sits on a speed a client asked for, and drops to false only once the
                // adapter is back on its own setting and settled.
                out[QStringLiteral("state")]    = o.value(QStringLiteral("state")).toString();
                out[QStringLiteral("switched")] = o.value(QStringLiteral("switched")).toBool();
                // The host's own view of whether something is streaming. Used to decide
                // whether it is even sensible to ask about putting the link back: a session
                // that is still running — or merely paused and resumable — is not finished.
                out[QStringLiteral("sessionActive")] =
                    o.value(QStringLiteral("session_active")).toBool();
                // StreamTweak 10.5.0: how this client reaches the host — "ethernet", "wifi",
                // "tailscale", "other"; absent from an older host. The dock's link badge (9.0.0).
                out[QStringLiteral("via")] = o.value(QStringLiteral("via")).toString();
            }
        }
        emit hostNetInfoReceived(computerIndex, out);
    });
    return true;
}

/*
 * ⚠️ 8.8.3 (StreamTweak #17): the re-request of the access state after an ERR_UNAUTHORIZED is
 * spaced out, at most once per host every kReauthGapMs.
 *
 * Unspaced, it closed a loop with no wait in it. ENROLL is not signed, so a host that has us
 * approved answers ENROLLED even when it refuses every SIGNED command — a client clock more than
 * 60 s off the host's is enough. "authorized" makes the Home ask NETINFO at once
 * (onStreamTweakAuthReceived), NETINFO comes back ERR_UNAUTHORIZED, which asked the access state
 * again, and so on: ~120 rounds a second on a OneXPlayer, 12,000 "Local link" lines in the client's
 * log and ~500 refusals a second in StreamTweak's, enough to fill the bridge's connection slots.
 * The loop came with 8.8.2, which taught requestHostNetInfo() to notice a revocation.
 *
 * A real revocation is still noticed at the first refusal: the gap only holds back the SECOND
 * re-request. The cost is that a host refusing us while approving us is asked again twice a minute
 * instead of 120 times a second.
 */
void ComputerModel::reauthAfterRejection(int computerIndex, const QString& uuid)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto it = m_reauthAt.constFind(uuid);
    if (it != m_reauthAt.constEnd() && now - it.value() >= 0 && now - it.value() < kReauthGapMs)
        return;
    m_reauthAt.insert(uuid, now);
    qInfo() << "StreamTweak refused a signed command; asking the access state again"
            << "(the host's log says why)";
    requestStreamTweakAuth(computerIndex);
}

void ComputerModel::restoreHostLink(int computerIndex)
{
    if (!bridgeAllowed(computerIndex)) return;   // see requestHostNetInfo()
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;

    NvComputer* computer = m_Computers[computerIndex];
    QString address;
    {
        QReadLocker lock(&computer->lock);
        address = computer->activeAddress.address();
    }
    if (address.isEmpty()) return;

    // Fire-and-forget: a host that predates 8.1.0, or is already back on its own speed,
    // simply has nothing to do. The UI follows the outcome through NETINFO regardless.
    m_streamTweakBridge.sendRestore(address, [](const QString&) {});
}

/*
 * ⚠️ 8.5.0 (security review): every string the StreamTweak section shows comes from the host —
 * game and app names, devices, Windows Update titles, Hue area names read from the bridge — and a
 * QML Text left in its default AutoText reads a string that starts like a tag as markup: an <img>
 * in a game's name would have made StreamLight fetch a picture from wherever it pointed. Here, at
 * the one door all of the section's replies come through, every "<" becomes the look-alike "‹",
 * which cannot open a tag. Ids are hex and covers base64: neither ever holds one.
 */
static QVariant neutraliseMarkup(const QVariant& value)
{
    switch (value.typeId()) {
    case QMetaType::QString: {
        QString text = value.toString();
        if (text.contains(QLatin1Char('<')))
            text.replace(QLatin1Char('<'), QChar(0x2039));
        return text;
    }
    case QMetaType::QVariantMap: {
        QVariantMap map = value.toMap();
        for (auto it = map.begin(); it != map.end(); ++it)
            it.value() = neutraliseMarkup(it.value());
        return map;
    }
    case QMetaType::QVariantList: {
        QVariantList list = value.toList();
        for (QVariant& item : list)
            item = neutraliseMarkup(item);
        return list;
    }
    default:
        return value;
    }
}

void ComputerModel::requestHostSection(int computerIndex, const QString& verb)
{
    // The reads the host section knows. Anything else would go out as a command of its own.
    static const QStringList kReads = { QStringLiteral("DASHBOARD"), QStringLiteral("APPS"),
                                        // STATS left in 9.0.0 with the Dashboard's row of numbers.
                                        QStringLiteral("NVIDIA"),
                                        QStringLiteral("UPDATESTATE"), QStringLiteral("LIBRARY"),
                                        // The Hue Sync tab (8.4.0, StreamTweak 10.1.0).
                                        QStringLiteral("HUESYNC") };
    // The Sessions tab's reads (8.0.0), in their only shapes: numbers, a hex session id and a
    // fixed track name — never a game name or a path (the host upper-cases the line anyway).
    static const QRegularExpression kSessionReads(QStringLiteral(
        "^(SESSIONS \\d{1,5} \\d{1,3} (ALL|MINE)"
        "|SESSION [0-9A-Fa-f]{6,32}"
        "|SERIES [0-9A-Fa-f]{6,32} (HL|RTT|DROPS|BR|DEC|GPU|POWER|ENC|CPU|PLIMIT|TEMP|PCAP)"
        "|COVER [0-9A-Fa-f]{6,32} \\d{1,2})$"));
    if (!kReads.contains(verb) && !kSessionReads.match(verb).hasMatch()) return;

    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit hostSectionReceived(computerIndex, verb, QVariantMap());
        return;
    }
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;

    NvComputer* computer = m_Computers[computerIndex];
    QString address, uuid;
    {
        QReadLocker lock(&computer->lock);
        address = computer->activeAddress.address();
        uuid = computer->uuid;
    }
    if (address.isEmpty()) {
        emit hostSectionReceived(computerIndex, verb, QVariantMap());
        return;
    }

    m_streamTweakBridge.requestHostSection(address, verb, [this, uuid, verb](const QString& reply) {
        const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
        if (computerIndex < 0) return;
        QVariantMap data;
        // "ERR" from a host older than 10.0.0, "STATS_UNAVAILABLE", or nothing on a timeout:
        // all of them are "no answer", which the page shows as such rather than as zeros.
        const QJsonDocument doc = QJsonDocument::fromJson(reply.toUtf8());
        if (doc.isObject()) data = neutraliseMarkup(doc.object().toVariantMap()).toMap();
        if (verb == QStringLiteral("LIBRARY") && !data.isEmpty()) noteLibraryState(uuid, data);
        emit hostSectionReceived(computerIndex, verb, data);
    });
}

void ComputerModel::setHostSetting(int computerIndex, const QString& command)
{
    // ⚠️ The shapes are fixed here, not only on the host: the host refuses anything else, and
    // this is the second lock on the same door — a QML mistake cannot become a command.
    static const QRegularExpression kWrite(QStringLiteral(
        "^(SETAUDIO (ON|OFF)|SETSENTINEL (ON|OFF)|SETAPP [0-9A-F]{16} (ON|OFF)"
        // Sync and restart (8.0.0, Library tab): no argument, so nothing to choose but the action.
        "|LIBSYNC"
        // One session out of the host's history (8.2.0, Sessions tab; StreamTweak 10.0.6).
        "|DELETESESSION [0-9A-Fa-f]{6,32}"
        // The Hue Sync tab (8.4.0, StreamTweak 10.1.0): pairing has no argument, the rules are
        // two switches — no address, key or area ever goes on the wire.
        "|HUEPAIR|SETHUE HOLD (ON|OFF)|SETHUE GIVEWAY (ANY|THIS))$"));
    if (!kWrite.match(command).hasMatch()) {
        emit hostSettingResult(computerIndex, command, QStringLiteral("ERR"));
        return;
    }
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit hostSettingResult(computerIndex, command, QString());
        return;
    }
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;

    NvComputer* computer = m_Computers[computerIndex];
    QString address, uuid;
    {
        QReadLocker lock(&computer->lock);
        address = computer->activeAddress.address();
        uuid = computer->uuid;
    }
    if (address.isEmpty()) {
        emit hostSettingResult(computerIndex, command, QString());
        return;
    }

    m_streamTweakBridge.sendHostSetting(address, command, [this, uuid, command](const QString& reply) {
        const int computerIndex = indexOfUuid(uuid);
        if (computerIndex < 0) return;
        qInfo() << "Host setting" << command << "→" << (reply.isEmpty() ? QStringLiteral("(no answer)") : reply);
        if (command == QStringLiteral("LIBSYNC") && reply == QStringLiteral("OK")) {
            // Followed from now on, wherever the user goes: see m_LibraryJobs.
            m_LibraryJobs.insert(uuid, LibraryJob{ QString(), QStringLiteral("scanning"), QDateTime::currentMSecsSinceEpoch() });
            if (!m_LibraryJobTimer.isActive()) m_LibraryJobTimer.start();
        }
        emit hostSettingResult(computerIndex, command, reply);
    });
}

// ── Hue Sync (8.4.0) ────────────────────────────────────────────────────────

bool ComputerModel::hueClientInstalled() const { return !HueSyncClient::executable().isEmpty(); }


QString ComputerModel::thisDeviceName() const { return QSysInfo::machineHostName(); }

void ComputerModel::hueTakeBack()
{
    // Off the GUI thread: closing Hue Sync waits for it to exit.
    m_HueTakenBackMs = QDateTime::currentMSecsSinceEpoch();
    QThreadPool::globalInstance()->start([this]() {
        const bool ok = HueSyncClient::restart();
        QMetaObject::invokeMethod(this, [this, ok]() { emit hueTakeBackDone(ok); }, Qt::QueuedConnection);
    });
}

bool ComputerModel::hueAutoTakeBack(int computerIndex) const
{
    const QString uuid = uuidAt(computerIndex);
    return !uuid.isEmpty() && QSettings().value(QStringLiteral("huesync/autoback/") + uuid, false).toBool();
}

void ComputerModel::setHueAutoTakeBack(int computerIndex, bool on)
{
    const QString uuid = uuidAt(computerIndex);
    if (uuid.isEmpty()) return;
    QSettings().setValue(QStringLiteral("huesync/autoback/") + uuid, on);
}

/*
 * "Take them back by itself": while Hue Sync runs here, ask each host that has the option on who
 * holds the bridge; if another device does, restart Hue Sync here once. A minute between two
 * restarts, so two devices with the option on cannot pass the lights to and fro every 20 s.
 *
 * 9.2.1 (Marcello, 15/12/2026): the lights stay with this device from the moment StreamLight opens
 * to the moment it closes, in use on the host or not. Up to 9.2.0 the watch acted only on a Hue
 * Sync already running here while another device streamed — never at StreamLight's start, never on
 * a Hue Sync not yet started, never on one running without syncing (displaced earlier: it does not
 * resume by itself) with the lights free. Now, 5 s after the start and every 20 s: no Hue Sync
 * here → it is started; lights free while it runs here → it is restarted, which makes it sync.
 * Both capped per run (m_HueStarts, m_HueIdleRestarts): a Hue Sync that never syncs is left alone.
 * StreamTweak 10.5.1 gives way to a device still talking to it, so the host does not fight back.
 */
void ComputerModel::watchHueLights()
{
    if (QDateTime::currentMSecsSinceEpoch() - m_HueTakenBackMs < 60000) return;
    // Nothing before the choice at a sign-in launch (8.2.0): the user may pick the desktop.
    if (SignInLaunch::get()->holding()) return;
    bool any = false;
    for (int i = 0; i < m_Computers.count() && !any; i++) any = hueAutoTakeBack(i);
    if (!any || !hueClientInstalled()) return;
    if (!HueSyncClient::running()) {
        if (m_HueStarts >= 2) return;
        m_HueStarts++;
        qInfo() << "Hue Sync: not running on this device — starting it to take the lights";
        hueTakeBack();
        return;
    }

    const QString me = QSysInfo::machineHostName();
    for (int i = 0; i < m_Computers.count(); i++) {
        if (!hueAutoTakeBack(i) || !bridgeAllowed(i)) continue;
        NvComputer* computer = m_Computers[i];
        QString address;
        {
            QReadLocker lock(&computer->lock);
            address = computer->activeAddress.address();
        }
        if (address.isEmpty()) continue;
        m_streamTweakBridge.requestHostSection(address, QStringLiteral("HUESYNC"), [this, me](const QString& reply) {
            const QJsonObject o = QJsonDocument::fromJson(reply.toUtf8()).object();
            const QJsonArray areas = o.value(QStringLiteral("areas")).toArray();
            bool anyActive = false;
            for (const QJsonValue& v : areas) {
                const QJsonObject a = v.toObject();
                if (!a.value(QStringLiteral("active")).toBool()) continue;
                anyActive = true;
                const QString device = a.value(QStringLiteral("device")).toString();
                if (device.compare(me, Qt::CaseInsensitive) == 0) {
                    m_HueIdleRestarts = 0;     // syncing here: the cap starts over
                    return;
                }
                // A stream whose device the bridge does not name is not fought over.
                if (device.isEmpty()) continue;
                if (QDateTime::currentMSecsSinceEpoch() - m_HueTakenBackMs < 60000) return;
                qInfo() << "Hue Sync: the lights went to" << device << "— taking them back";
                hueTakeBack();
                return;
            }
            // 9.2.1: nobody streams, yet Hue Sync runs here — not syncing. Only on a bridge the host
            // reads, with areas to sync to; an unreadable one says nothing about who streams.
            const QJsonObject bridge = o.value(QStringLiteral("bridge")).toObject();
            if (anyActive || areas.isEmpty() || !bridge.value(QStringLiteral("paired")).toBool()
                    || !bridge.value(QStringLiteral("readable")).toBool(true))
                return;
            if (QDateTime::currentMSecsSinceEpoch() - m_HueTakenBackMs < 60000) return;
            if (m_HueIdleRestarts >= 2) {
                if (m_HueIdleRestarts++ == 2)
                    qInfo() << "Hue Sync: runs here without syncing after two restarts — left alone";
                return;
            }
            m_HueIdleRestarts++;
            qInfo() << "Hue Sync: runs here but nobody is syncing — restarting it to take the lights";
            hueTakeBack();
        });
    }
}

void ComputerModel::noteLibraryState(const QString& uuid, const QVariantMap& state)
{
    const QVariantMap job = state.value(QStringLiteral("job")).toMap();
    const QString phase = job.value(QStringLiteral("phase")).toString();
    static const QStringList kRunning = { QStringLiteral("scanning"), QStringLiteral("writing"), QStringLiteral("stopping"),
                                          QStringLiteral("starting"), QStringLiteral("waiting") };
    const int row = indexOfUuid(uuid);
    const QString before = row >= 0 ? data(index(row), ServerRestartRole).toString() : QString();

    if (kRunning.contains(phase)) {
        LibraryJob& j = m_LibraryJobs[uuid];
        if (j.sinceMs == 0) j.sinceMs = QDateTime::currentMSecsSinceEpoch();
        j.phase = phase;
        j.server = state.value(QStringLiteral("server")).toString();
        if (!m_LibraryJobTimer.isActive()) m_LibraryJobTimer.start();
    } else {
        m_LibraryJobs.remove(uuid);
        if (m_LibraryJobs.isEmpty()) m_LibraryJobTimer.stop();
    }

    if (row >= 0 && data(index(row), ServerRestartRole).toString() != before)
        emit dataChanged(index(row), index(row), { ServerRestartRole });
}

void ComputerModel::pollLibraryJobs()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QStringList uuids = m_LibraryJobs.keys();
    for (const QString& uuid : uuids) {
        // A job the host stopped answering about: let it go after four minutes.
        if (now - m_LibraryJobs.value(uuid).sinceMs > 4 * 60 * 1000) {
            noteLibraryState(uuid, QVariantMap{ { QStringLiteral("job"), QVariantMap{ { QStringLiteral("phase"), QStringLiteral("failed") } } } });
            continue;
        }
        const int row = indexOfUuid(uuid);
        if (row < 0) { m_LibraryJobs.remove(uuid); continue; }
        QString address;
        {
            QReadLocker lock(&m_Computers[row]->lock);
            address = m_Computers[row]->activeAddress.address();
        }
        if (address.isEmpty()) continue;
        // The bridge is not the streaming server: it answers right through the restart.
        m_streamTweakBridge.requestHostSection(address, QStringLiteral("LIBRARY"), [this, uuid](const QString& reply) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply.toUtf8());
            if (doc.isObject()) noteLibraryState(uuid, doc.object().toVariantMap());
        });
    }
    if (m_LibraryJobs.isEmpty()) m_LibraryJobTimer.stop();
}

QString ComputerModel::hostStageImageFor(int computerIndex, bool lightTheme) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return QString();
    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    return lightTheme && computer->stageImageLightSet ? computer->stageImagePathLight
                                                      : computer->stageImagePath;
}

void ComputerModel::setHostStageBackgroundFor(int computerIndex, const QString& imagePath, bool lightTheme)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    NvComputer* computer = m_Computers[computerIndex];
    QString uuid;
    {
        QReadLocker lock(&computer->lock);
        uuid = computer->uuid;
    }
    if (uuid.isEmpty()) return;
    m_ComputerManager->setStageBackground(uuid, imagePath, lightTheme);
    // computerStateChanged only reaches the model on the next poll tick, and the user has
    // just picked a picture — repaint now so the stage answers the click.
    QModelIndex idx = createIndex(computerIndex, 0);
    emit dataChanged(idx, idx, { StageImageRole });
}

bool ComputerModel::hostStageShared(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return true;
    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    return !computer->stageImageLightSet;
}

void ComputerModel::setHostStageShared(int computerIndex, bool shared)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    NvComputer* computer = m_Computers[computerIndex];
    QString uuid;
    {
        QReadLocker lock(&computer->lock);
        uuid = computer->uuid;
    }
    if (uuid.isEmpty()) return;
    m_ComputerManager->setStageBackgroundShared(uuid, shared);
    QModelIndex idx = createIndex(computerIndex, 0);
    emit dataChanged(idx, idx, { StageImageRole });
}

void ComputerModel::rememberStagePicture(const QString& imagePath)
{
    // Called on Apply only (7.0.0): the panel previews as the cursor moves, and a picture the
    // user looked at and then cancelled must not push a real one out of the list.
    if (!imagePath.isEmpty() && imagePath != QLatin1String("@game")) {
        QSettings settings;
        QStringList recent = settings.value(QStringLiteral("stage/recentPictures")).toStringList();
        recent.removeAll(imagePath);
        recent.prepend(imagePath);
        while (recent.count() > 3) recent.removeLast();
        settings.setValue(QStringLiteral("stage/recentPictures"), recent);
    }
}

QStringList ComputerModel::recentStagePictures() const
{
    QSettings settings;
    QStringList out;
    for (const QString& p : settings.value(QStringLiteral("stage/recentPictures")).toStringList()) {
        if (QFileInfo::exists(p)) out.append(p);
    }
    return out;
}

void ComputerModel::setHostShowLastPlayed(int computerIndex, bool shown)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;

    NvComputer* computer = m_Computers[computerIndex];
    QString uuid;
    {
        QReadLocker lock(&computer->lock);
        uuid = computer->uuid;
    }
    if (uuid.isEmpty()) return;

    m_ComputerManager->setShowLastPlayed(uuid, shown);

    // Home behind Options → Background is the preview: it follows the switch now.
    QModelIndex idx = createIndex(computerIndex, 0);
    emit dataChanged(idx, idx, { ShowLastPlayedRole });
}

void ComputerModel::setHostHomeDim(int computerIndex, int percent)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;

    NvComputer* computer = m_Computers[computerIndex];
    QString uuid;
    {
        QReadLocker lock(&computer->lock);
        uuid = computer->uuid;
    }
    if (uuid.isEmpty()) return;

    m_ComputerManager->setHomeDim(uuid, qBound(0, percent, int(HomeDimMax)));

    // Same reason as setHostStageBackgroundFor: the slider is being dragged, and Home has to
    // follow it now rather than on the next poll tick.
    QModelIndex idx = createIndex(computerIndex, 0);
    emit dataChanged(idx, idx, { HomeDimRole });
}

QVariantMap ComputerModel::hostWakeMacs(int computerIndex) const
{
    QVariantMap out;
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return out;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    out["reported"] = computer->macAddress.isEmpty() ? QString()
                                                     : QString(computer->macAddress.toHex(':')).toUpper();
    out["extra"] = computer->wakeMacAddress.isEmpty() ? QString()
                                                      : QString(computer->wakeMacAddress.toHex(':')).toUpper();
    return out;
}

bool ComputerModel::setHostWakeMac(int computerIndex, const QString& text)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return false;

    NvComputer* computer = m_Computers[computerIndex];
    QString uuid;
    {
        QReadLocker lock(&computer->lock);
        uuid = computer->uuid;
    }
    if (uuid.isEmpty()) return false;

    QString digits = text.trimmed();
    digits.remove(':').remove('-').remove('.').remove(' ');

    QByteArray mac;
    if (!digits.isEmpty()) {
        static const QRegularExpression hex12(QStringLiteral("^[0-9A-Fa-f]{12}$"));
        if (!hex12.match(digits).hasMatch()) return false;
        mac = QByteArray::fromHex(digits.toLatin1());
        // All zeros is what Sunshine reports when it has no MAC; the low bit of the first byte
        // marks a group address, which no network card has.
        if (mac == QByteArray(6, '\0') || (quint8(mac[0]) & 0x01)) return false;
    }

    if (!m_ComputerManager->setWakeMacAddress(uuid, mac)) return false;

    // The Wake tile depends on it (WakeableRole): repaint now, not on the next poll.
    QModelIndex idx = createIndex(computerIndex, 0);
    emit dataChanged(idx, idx, { WakeableRole, DetailsRole });
    return true;
}

bool ComputerModel::heldAsleep(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return false;
    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    return computer->heldAsleep;
}

bool ComputerModel::bridgeAllowed(int computerIndex) const
{
    return streamTweakEnabled(computerIndex) && !heldAsleep(computerIndex);
}

bool ComputerModel::streamTweakEnabled(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return false;
    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    return computer->streamTweakEnabled;
}

void ComputerModel::setStreamTweakEnabled(int computerIndex, bool enabled)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;

    NvComputer* computer = m_Computers[computerIndex];
    QString uuid;
    {
        QReadLocker lock(&computer->lock);
        uuid = computer->uuid;
    }
    if (uuid.isEmpty()) return;

    m_ComputerManager->setStreamTweakEnabled(uuid, enabled);

    // Repaint now, not on the next poll tick. Every probe timer and every feature gate is a
    // binding on this role, so switching off has to take the features away in the same frame
    // as the click — the alternative is a switch that appears to do nothing until you leave
    // the screen and come back.
    QModelIndex idx = createIndex(computerIndex, 0);
    emit dataChanged(idx, idx, { StreamTweakEnabledRole });
}

void ComputerModel::probeStreamTweakPresence(int computerIndex)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;

    // Not even CAPS to a host held asleep: any connection wakes it (see bridgeAllowed()).
    if (heldAsleep(computerIndex)) {
        emit streamTweakPresenceReceived(computerIndex, false, QString(), QString());
        return;
    }

    NvComputer* computer = m_Computers[computerIndex];
    QString address, uuid;
    {
        QReadLocker lock(&computer->lock);
        address = computer->activeAddress.address();
        uuid = computer->uuid;
    }
    if (address.isEmpty()) {
        // Offline, or no address resolved yet — nothing to ask. The tab distinguishes this
        // from "asked and got nothing" using the host's own online state.
        emit streamTweakPresenceReceived(computerIndex, false, QString(), QString());
        return;
    }

    // CAPS and not STATUS: it is the one verb that needs no authentication, so it answers on
    // a host that has never approved this client — which is precisely the host the user is
    // in the tab to ask about. Anything that isn't a CAPS1 line (empty on timeout, "ERR"
    // from a pre-7.1 host, a plain Sunshine box refusing the port) means not found.
    m_streamTweakBridge.requestCaps(address,
        [this, uuid](const QString& caps) {
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex < 0) return;
            const bool found = caps.startsWith(QLatin1String("CAPS1"));
            // "clip=on|off" rides on the same line from StreamTweak 8.7.0, "mic=on|off|setup" from
            // 10.8.0; absent before.
            QString clip, mic;
            if (found) {
                for (const QString& token : caps.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                    if (token.startsWith(QLatin1String("clip=")))
                        clip = token.mid(5);
                    else if (token.startsWith(QLatin1String("mic=")))
                        mic = token.mid(4);
                }
            }
            emit streamTweakPresenceReceived(computerIndex, found, clip, mic);
        });
}

void ComputerModel::refreshTailscale(int computerIndex)
{
    // Note this only drops the endpoint we would have LEARNED from the bridge. Tailscale
    // itself keeps working: the range classification in NvComputer is independent of us.
    if (!bridgeAllowed(computerIndex)) return;   // see requestHostNetInfo()
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;

    NvComputer* computer = m_Computers[computerIndex];
    QString uuid, probeAddress;
    {
        QReadLocker lock(&computer->lock);
        uuid = computer->uuid;
        probeAddress = computer->activeAddress.address();
    }
    if (uuid.isEmpty() || probeAddress.isEmpty()) return;

    // The callback is bound to this probe, so concurrent requests on the shared
    // bridge can never deliver one host's answer to another.
    m_streamTweakBridge.requestTailscale(probeAddress,
        [this, uuid](const QString& tailscaleIp) {
            if (tailscaleIp.isEmpty() || tailscaleIp == QStringLiteral("NOT_DETECTED")) {
                return;
            }
            // ⚠️ 8.8.3 (StreamTweak #17): only an address is an answer. A refused command comes back
            // as "ERR_UNAUTHORIZED", and that string used to be stored as the host's Tailscale
            // address — saved with the host, shown on its card ("Tailscale  ERR_UNAUTHORIZED") and
            // added to the addresses the poller tries. StreamTweak only ever sends an IP here.
            if (QHostAddress(tailscaleIp.trimmed()).isNull()) {
                qInfo() << "Ignoring a TAILSCALE reply that is not an address:" << tailscaleIp.left(40);
                return;
            }
            if (m_ComputerManager != nullptr) {
                m_ComputerManager->setTailscaleAddress(uuid, tailscaleIp);
            }
        });
}

bool ComputerModel::clientHasTailscale() const
{
    return !TailscaleManager::discoverExecutable().isEmpty();
}

bool ComputerModel::prepareTailscaleSession(int computerIndex)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return false;

    NvComputer* computer = m_Computers[computerIndex];
    QWriteLocker lock(&computer->lock);
    if (computer->tailscaleAddress.isNull()) return false;

    // Force the active connection onto Tailscale for this session. preferTailscaleAddress
    // keeps the poller from collapsing back onto the LAN while browsing apps / streaming.
    computer->preferTailscaleAddress = true;
    computer->activeAddress = computer->tailscaleAddress;
    return true;
}

void ComputerModel::clearTailscalePreferences()
{
    for (int i = 0; i < m_Computers.count(); i++) {
        NvComputer* c = m_Computers[i];
        bool changed = false;
        {
            QWriteLocker lock(&c->lock);
            if (c->preferTailscaleAddress) {
                c->preferTailscaleAddress = false;
                changed = true;
            }
            // NOTE: we intentionally do NOT optimistically set activeAddress = localAddress
            // here. The poller's LAN-preferred re-probe (PcMonitorThread::run) already moves
            // the active connection back to the LAN within a poll cycle whenever the LAN is
            // actually reachable. Forcing it here caused a visible flap when away (LAN down):
            // returning Home set activeAddress to the unreachable LAN IP, the next poll
            // reverted it to Tailscale, the badge bounced AVAILABLE<->TAILSCALE on every Home
            // return, and a launch right after Home stalled probing the dead LAN IP first.
        }
        if (changed) {
            emit dataChanged(index(i, 0), index(i, 0));
        }
    }
}

void ComputerModel::handleComputerStateChanged(NvComputer* computer)
{
    QVector<NvComputer*> newComputerList = m_ComputerManager->getComputers();

    // Reset the model if the structural layout of the list has changed
    if (m_Computers != newComputerList) {
        beginResetModel();
        m_Computers = newComputerList;
        endResetModel();
        bumpLayoutRevision();
    }
    else {
        // Let the view know that this specific computer changed
        int index = m_Computers.indexOf(computer);
        emit dataChanged(createIndex(index, 0), createIndex(index, 0));
    }
}

void ComputerModel::shutdownHost(int computerIndex)
{
    // Powering off the CLIENT is not a StreamTweak feature and is not affected — that lives
    // in SystemProperties. Only the host half goes away.
    if (!bridgeAllowed(computerIndex)) return;   // see requestHostNetInfo()

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);

    QString address = computer->activeAddress.address();
    if (address.isEmpty())
        return;

    m_streamTweakBridge.sendShutdown(address);
}

void ComputerModel::requestPowerCaps(int computerIndex)
{
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit powerCapsReceived(computerIndex, false, QStringList(), false);
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);

    QString address = computer->activeAddress.address();
    const QString uuid = computer->uuid;
    if (address.isEmpty()) {
        emit powerCapsReceived(computerIndex, false, QStringList(), false);
        return;
    }

    m_streamTweakBridge.requestPowerCaps(address,
        [this, uuid](const QString& response) {
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex < 0) return;
            // An older host answers "ERR" (unknown verb) or nothing: not an empty list of
            // modes, but "ask me the old way".
            QJsonObject obj = QJsonDocument::fromJson(response.toUtf8()).object();
            if (!obj.contains(QLatin1String("modes"))) {
                emit powerCapsReceived(computerIndex, false, QStringList(), false);
                return;
            }
            QStringList modes;
            for (const QJsonValue& v : obj.value(QLatin1String("modes")).toArray())
                modes << v.toString();
            emit powerCapsReceived(computerIndex, true, modes,
                                   obj.value(QLatin1String("wake_lan")).toBool());
        });
}

void ComputerModel::powerHost(int computerIndex, const QString& mode, bool installUpdates)
{
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit powerHostResult(computerIndex, mode, false);
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);

    QString address = computer->activeAddress.address();
    const QString uuid = computer->uuid;
    if (address.isEmpty()) {
        emit powerHostResult(computerIndex, mode, false);
        return;
    }

    m_streamTweakBridge.sendPower(address, mode, installUpdates,
        [this, uuid, mode](const QString& response) {
            bool ok = response.trimmed() == QLatin1String("OK");
            if (!ok)
                qWarning() << "POWER" << mode << "refused by host:" << response;
            // Asleep or hibernating: from here on, not one connection until Wake — the next
            // poll would otherwise be the packet that wakes it (NvComputer::heldAsleep).
            // ⚠️ By the uuid the command went to. This used to read the row the request was
            // made with, so a list that moved while the host answered held a DIFFERENT host
            // asleep — and left the one that had just gone to sleep being polled awake.
            if (ok && (mode == QLatin1String("sleep") || mode == QLatin1String("hibernate")))
                m_ComputerManager->setHeldAsleep(uuid, true);
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex >= 0)
                emit powerHostResult(computerIndex, mode, ok);
        });
}

void ComputerModel::requestUpdateState(int computerIndex)
{
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit updateStateReceived(computerIndex, false);
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);

    QString address = computer->activeAddress.address();
    const QString uuid = computer->uuid;
    if (address.isEmpty()) {
        emit updateStateReceived(computerIndex, false);
        return;
    }

    m_streamTweakBridge.requestUpdateState(address,
        [this, uuid](const QString& response) {
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex < 0) return;
            // {"pending":true} → true; anything else (incl. "ERR" from a legacy host,
            // "" on timeout, or {"pending":false}) → false.
            bool pending = response.contains(QLatin1String("\"pending\":true"));
            emit updateStateReceived(computerIndex, pending);
        });
}

// ── Remote PIN unlock ────────────────────────────────────────────────────────

void ComputerModel::requestLockState(int computerIndex)
{
    // supported=false, which every caller already reads as "this host cannot tell us" — the
    // same conclusion, arrived at without a round trip.
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit lockStateReceived(computerIndex, false, false);
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);

    QString address = computer->activeAddress.address();
    const QString uuid = computer->uuid;
    if (address.isEmpty()) {
        emit lockStateReceived(computerIndex, false, false);
        return;
    }

    m_streamTweakBridge.requestLockState(address,
        [this, uuid](const QString& response) {
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex < 0) return;
            // An empty reply or "ERR" is a host that does not know the command. That is a
            // different answer from "not locked", and collapsing the two would march us
            // past the PIN pad and into a session with a logon screen behind it.
            bool supported = response.contains(QLatin1String("\"locked\""));
            bool locked    = response.contains(QLatin1String("\"locked\":true"));
            emit lockStateReceived(computerIndex, supported, locked);
        });
}

QVariantMap ComputerModel::hostPowerChoice(const QString& hostUuid) const
{
    const QStringList choice = PlaytimeManager::get()->powerChoiceOn(hostUuid);
    QVariantMap out;
    out[QStringLiteral("host")]   = choice.value(0);
    out[QStringLiteral("client")] = choice.value(1);
    return out;
}

void ComputerModel::setHostPowerChoice(const QString& hostUuid, const QString& hostMode,
                                       const QString& clientMode)
{
    PlaytimeManager::get()->setPowerChoice(hostUuid, hostMode, clientMode);
}

QString ComputerModel::hostStageImage(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return QString();
    const QString path = data(index(computerIndex, 0), StageImageRole).toString();
    // "@game" (08/12/2026) is Home's choice of the last game's wallpaper, not a file.
    return path == QLatin1String("@game") ? QString() : path;
}

void ComputerModel::requestGameArt(const QString& hostUuid, const QString& gameName)
{
    GameArtStore* store = GameArtStore::get();
    const int computerIndex = indexOfUuid(hostUuid);
    // A host this client put to sleep is not touched (§77), and not marked either: a later
    // look, once it is awake, asks again. Without a host at all, Steam by name only.
    if (computerIndex >= 0 && heldAsleep(computerIndex)) return;
    // An offline host with StreamTweak is waited for rather than passed over: it knows games
    // Steam's search cannot find (GOG, Xbox). Home asks again when it comes online.
    if (computerIndex >= 0 && bridgeAllowed(computerIndex)) {
        NvComputer* computer = m_Computers[computerIndex];
        QReadLocker lock(&computer->lock);
        if (computer->state != NvComputer::CS_ONLINE) return;
    }
    if (!store->begin(gameName)) return;
    if (computerIndex < 0 || !bridgeAllowed(computerIndex)) {
        store->fromHost(gameName, QJsonObject());
        return;
    }
    askGameArt(hostUuid, gameName, 0);
}

void ComputerModel::askGameArt(const QString& hostUuid, const QString& gameName, int attempt)
{
    constexpr int RetryMs = 4000;
    constexpr int Retries = 3;

    GameArtStore* store = GameArtStore::get();
    const int computerIndex = indexOfUuid(hostUuid);
    if (computerIndex < 0 || !bridgeAllowed(computerIndex)) {
        if (computerIndex >= 0 && heldAsleep(computerIndex)) store->cancel(gameName);
        else store->fromHost(gameName, QJsonObject());
        return;
    }
    NvComputer* computer = m_Computers[computerIndex];
    QString address;
    {
        QReadLocker lock(&computer->lock);
        address = computer->activeAddress.address();
    }
    if (address.isEmpty()) {
        store->fromHost(gameName, QJsonObject());
        return;
    }

    // The game by StreamTweak's id, like LIBRARY: no name on the wire.
    m_streamTweakBridge.requestHostSection(address,
        QStringLiteral("GAMEART ") + GameArtStore::hostGameId(gameName),
        [this, hostUuid, gameName, attempt](const QString& reply) {
            const QJsonObject o = QJsonDocument::fromJson(reply.toUtf8()).object();
            if (o.value(QStringLiteral("pending")).toBool()) {
                if (attempt < Retries) {
                    QTimer::singleShot(RetryMs, this, [this, hostUuid, gameName, attempt]() {
                        askGameArt(hostUuid, gameName, attempt + 1);
                    });
                }
                else {
                    // Still looking on the host: nothing is decided, so nothing is written — the
                    // next look at this game asks again (26/11/2026; it used to fall back to Steam
                    // and remember "nothing").
                    GameArtStore::get()->cancel(gameName);
                }
                return;
            }
            GameArtStore::get()->fromHost(gameName, o);
        });
}

void ComputerModel::checkGameAfterQuit(const QString& hostUuid, const QString& appName)
{
    // Eight seconds: a host that CAN close the game needs a moment — Sunshine and its forks ask
    // the game to exit and wait up to five seconds by default before forcing it — and asking
    // sooner would report a game that was about to go.
    constexpr int SettleMs = 8000;

    QTimer::singleShot(SettleMs, this, [this, hostUuid, appName]() {
        askGameAliveAfterQuit(hostUuid, appName, 0);
    });
}

void ComputerModel::askGameAliveAfterQuit(const QString& hostUuid, const QString& appName, int attempt)
{
    /*
     * 8.2.0: a "still running" is asked again before it is said. Eight seconds is not enough for
     * every game: Ace Combat 8 (started through start_protected_game.exe, its anti-cheat) left
     * 12 s after Vibeshine ended it — GAMEALIVE at +9 s, Steam's own log saying the processes
     * exited 3 s later, twice (26/10 and 28/10) — and the notice said a game was running that
     * was a moment from gone. So: every 4 s, six more times (32 s after the Quit in all), and
     * the notice only if the game is still there at the last one. A game Vibeshine cannot
     * close at all (the Xbox app case this exists for) is still running then.
     */
    constexpr int RetryMs = 4000;
    constexpr int Retries = 6;

    const int computerIndex = indexOfUuid(hostUuid);
    if (computerIndex < 0 || !bridgeAllowed(computerIndex))   // see requestHostNetInfo()
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QString address;
    {
        QReadLocker lock(&computer->lock);
        address = computer->activeAddress.address();
    }
    if (address.isEmpty())
        return;

    m_streamTweakBridge.requestGameAlive(address,
        [this, hostUuid, appName, attempt](const QString& response) {
            // Empty or ERR is a host before 9.2.3: nothing to say, as before.
            const QJsonObject o = QJsonDocument::fromJson(response.toUtf8()).object();
            if (!o.value(QStringLiteral("known")).toBool() ||
                !o.value(QStringLiteral("running")).toBool()) {
                if (attempt > 0)
                    qInfo() << "GAMEALIVE after Quit: the game closed" << (8 + attempt * RetryMs / 1000)
                            << "s after the Quit";
                return;
            }

            const QString game = o.value(QStringLiteral("game")).toString();
            if (attempt < Retries) {
                QTimer::singleShot(RetryMs, this, [this, hostUuid, appName, attempt]() {
                    askGameAliveAfterQuit(hostUuid, appName, attempt + 1);
                });
                return;
            }
            qInfo() << "GAMEALIVE after Quit:" << (game.isEmpty() ? appName : game)
                    << "is still running on the host";
            emit gameStillRunningAfterQuit(hostUuid, game.isEmpty() ? appName : game);
        });
}

void ComputerModel::matchHostLinkSpeed(int computerIndex)
{
    // ⚠️ Must emit, not just return: the wake flow's last step waits for
    // linkMatchProgress(running=false) to finish, so a silent return would hang it on a host
    // whose integration is off.
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit linkMatchProgress(computerIndex, false, QString());
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];

    // appId -1: there is no game here, so the cascade stops at the host profile. Passing a
    // real game's id would apply that game's overrides to a decision that is not about it.
    StreamingPreferences* prefs = AppSettingsManager::get()->buildPrefs(
        StreamingPreferences::get(), computer->uuid, -1, this);

    // Twenty-odd seconds of renegotiation: long enough for the rows to move under it.
    const QString uuid = computer->uuid;
    LinkMatcher* matcher = new LinkMatcher(this);
    connect(matcher, &LinkMatcher::stage, this,
            [this, uuid](const QString& detail) {
                const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
                if (computerIndex >= 0)
                    emit linkMatchProgress(computerIndex, true, detail);
            });
    connect(matcher, &LinkMatcher::finished, this,
            [this, uuid, matcher, prefs](bool, const QString&) {
                const int computerIndex = indexOfUuid(uuid);
                if (computerIndex >= 0)
                    emit linkMatchProgress(computerIndex, false, QString());
                matcher->deleteLater();
                prefs->deleteLater();
            });

    matcher->start(computer, prefs);
}

void ComputerModel::markUnlockSession(int computerIndex, bool begin)
{
    if (!bridgeAllowed(computerIndex)) return;   // see requestHostNetInfo()
    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;
    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    QString address = computer->activeAddress.address();
    if (address.isEmpty())
        return;

    if (begin)
        m_streamTweakBridge.sendUnlockBegin(address);
    else
        m_streamTweakBridge.sendUnlockEnd(address);
}

// ── Remote "Update host" (Windows Update Agent on the host) ──────────────────

void ComputerModel::startUpdateCheck(int computerIndex)
{
    if (!bridgeAllowed(computerIndex)) return;   // see requestHostNetInfo()
    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;
    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    QString address = computer->activeAddress.address();
    if (address.isEmpty())
        return;
    m_streamTweakBridge.sendUpdateCheck(address);
}

void ComputerModel::startUpdateInstall(int computerIndex, const QString& scope)
{
    if (!bridgeAllowed(computerIndex)) return;   // see requestHostNetInfo()
    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;
    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    QString address = computer->activeAddress.address();
    if (address.isEmpty())
        return;
    m_streamTweakBridge.sendUpdateNow(address, scope);
}

void ComputerModel::requestUpdateProgress(int computerIndex)
{
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit updateProgressReceived(computerIndex, QVariantMap{{ "phase", "IDLE" }});
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;
    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    QString address = computer->activeAddress.address();
    const QString uuid = computer->uuid;
    if (address.isEmpty()) {
        emit updateProgressReceived(computerIndex, QVariantMap{{ "phase", "IDLE" }});
        return;
    }

    m_streamTweakBridge.requestUpdateProgress(address,
        [this, uuid](const QString& response) {
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex < 0) return;
            // Empty/"ERR" (host unreachable, e.g. rebooting, or legacy) → IDLE so the UI
            // can resolve the job. Otherwise parse the JSON snapshot into a QVariantMap.
            if (response.isEmpty() || response.startsWith(QLatin1String("ERR"))) {
                emit updateProgressReceived(computerIndex, QVariantMap{{ "phase", "IDLE" }});
                return;
            }
            QJsonDocument doc = QJsonDocument::fromJson(response.toUtf8());
            if (!doc.isObject()) {
                emit updateProgressReceived(computerIndex, QVariantMap{{ "phase", "IDLE" }});
                return;
            }
            emit updateProgressReceived(computerIndex, doc.object().toVariantMap());
        });
}

void ComputerModel::requestStreamTweakStatus(int computerIndex)
{
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit streamTweakStatusReceived(computerIndex, QString());
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);

    QString address = computer->activeAddress.address();
    const QString uuid = computer->uuid;
    if (address.isEmpty()) {
        emit streamTweakStatusReceived(computerIndex, QString());
        return;
    }

    // Per-request callback: the response is delivered only to this caller.
    m_streamTweakBridge.requestStatus(address,
        [this, uuid](const QString& status) {
            // The re-request of the access state below goes by this row too: on the stale
            // one it enrolled — and showed a PIN for — a different host.
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex < 0) return;
            if (status == QLatin1String("ERR_UNAUTHORIZED")) {
                // Authorization was lost (e.g. revoked on the host while we were
                // authorized). Hide the NIC line and refresh the access state so the
                // badge flips back and the PIN/approval flow resumes automatically —
                // never surface the raw protocol error to the user.
                emit streamTweakStatusReceived(computerIndex, QString());
                reauthAfterRejection(computerIndex, uuid);
                return;
            }
            emit streamTweakStatusReceived(computerIndex, status);
        });
}

void ComputerModel::requestStreamTweakAuth(int computerIndex)
{
    // "none" is what a host that doesn't run StreamTweak reports, and it is what hides the
    // access chip and every Options tile gated on "authorized" — so switching the
    // integration off takes the whole UI surface with it for free, with no separate gates.
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit streamTweakAuthReceived(computerIndex, QStringLiteral("none"), QString());
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);

    QString address = computer->activeAddress.address();
    QString uuid    = computer->uuid;
    if (address.isEmpty()) {
        emit streamTweakAuthReceived(computerIndex, QStringLiteral("none"), QString());
        return;
    }

    // First ask whether the host enforces authentication. If it doesn't
    // ("auth=optional", i.e. Require-auth off), the integration works without
    // approval — report "open" and never enroll or prompt for a PIN. Legacy or
    // non-StreamTweak hosts don't understand CAPS → "none" (badge hidden).
    const qint64 capsAsked = QDateTime::currentMSecsSinceEpoch();
    m_streamTweakBridge.requestCaps(address,
        [this, uuid, address, capsAsked](const QString& caps) {
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex < 0) return;
            if (!caps.startsWith(QLatin1String("CAPS1"))) {
                m_streamTweakPins.remove(uuid);
                emit streamTweakAuthReceived(computerIndex, QStringLiteral("none"), QString());
                return;
            }
            // ⚠️ Here, not at the outcomes below. The key means "this host runs StreamTweak",
            // and a CAPS1 reply is the proof of exactly that; whether the host then approves
            // us, holds us pending or denies us is a separate question about permission.
            // Recording it only on open/authorized left a real trap: a client sitting at
            // "pending" when the user upgraded would be seeded OFF, and with the integration
            // off it stops enrolling — so the approval could never arrive and the only way
            // out was finding the switch by hand.
            rememberStreamTweakSeen(uuid);

            // StreamLight 8.0: the host section needs "host=1" (StreamTweak 10.0.0); "ver=" lets
            // the card name an older host as too old rather than as missing.
            {
                bool hostSection = false;
                QString version;
                qint64 hostTime = 0;
                for (const QString& token : caps.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                    if (token == QLatin1String("host=1")) hostSection = true;
                    else if (token.startsWith(QLatin1String("ver="))) version = token.mid(4);
                    else if (token.startsWith(QLatin1String("time="))) hostTime = token.mid(5).toLongLong();
                }
                // The host's clock against this device's (StreamTweak 10.5.0, 04/12/2026): a skew past
                // the ±60 s the bridge allows has every signed command refused, and the host never says
                // why. Judged only on a quick reply, against the middle of the round trip; only SAID,
                // never used to sign (an unsigned clock must not move the window — Marcello's choice).
                int clockSkew = 0;
                const qint64 answered = QDateTime::currentMSecsSinceEpoch();
                if (hostTime > 0 && answered - capsAsked < 1500) {
                    const qint64 skewMs = hostTime - (capsAsked + answered) / 2;
                    clockSkew = int(qBound(qint64(-86400), skewMs / 1000, qint64(86400)));
                    if (qAbs(clockSkew) > 50)
                        qWarning() << "[bridge] this device's clock is" << -clockSkew
                                   << "s off the host's — signed commands will be refused past ±60 s";
                }
                emit streamTweakCapsReceived(computerIndex, hostSection, version, clockSkew);
            }

            if (caps.contains(QLatin1String("auth=optional"))) {
                m_streamTweakPins.remove(uuid);
                emit streamTweakAuthReceived(computerIndex, QStringLiteral("open"), QString());
                return;
            }

            // auth=required → enroll, reusing one stable 4-digit PIN per host while
            // pending so the host keeps showing the same number to compare.
            QString pin = m_streamTweakPins.value(uuid);
            if (pin.isEmpty()) {
                pin = QString::number(QRandomGenerator::global()->bounded(10000)).rightJustified(4, '0');
                m_streamTweakPins.insert(uuid, pin);
            }
            m_streamTweakBridge.enroll(address, pin,
                [this, uuid, pin](const QString& reply) {
                    // A second round trip, so a second chance for the rows to have moved: the
                    // PIN popup names the host at this row.
                    const int computerIndex = indexOfUuid(uuid);
                    if (computerIndex < 0) return;
                    QString state;
                    if (reply == QLatin1String("ENROLLED"))     state = QStringLiteral("authorized");
                    else if (reply == QLatin1String("PENDING")) state = QStringLiteral("pending");
                    else if (reply == QLatin1String("DENIED"))  state = QStringLiteral("denied");
                    else                                         state = QStringLiteral("none");
                    // The PIN matters only while pending; drop it otherwise so a later
                    // re-request starts a fresh attempt with a new PIN.
                    if (state != QLatin1String("pending"))
                        m_streamTweakPins.remove(uuid);
                    // (Nothing to record here: the CAPS1 reply that got us this far already
                    //  did it.)
                    emit streamTweakAuthReceived(computerIndex, state,
                                                 state == QLatin1String("pending") ? pin : QString());
                });
        });
}

// ── "This host runs StreamTweak" ─────────────────────────────────────────────
//
// ⚠️ This key outlived its original reader and now has exactly one job: seeding the per-host
// StreamTweak switch for hosts stored by a build that predates it. Without that seed, a
// default of off would be a regression shipped in a release — everyone already using
// StreamTweak would upgrade and silently lose the integration. NvComputer's QSettings
// constructor is the reader; see the note there.
//
// (It used to decide how long the wake flow waited for StreamTweak to come up. The switch
// answers that outright now, so the wake takes one fixed cap and no longer guesses.)

static const QString kSeenGroup = QStringLiteral("streamtweakSeen");

void ComputerModel::rememberStreamTweakSeen(const QString& uuid)
{
    if (uuid.isEmpty()) return;
    QSettings settings;
    settings.setValue(kSeenGroup + QLatin1Char('/') + uuid, true);
}

void ComputerModel::requestAppStores(int computerIndex)
{
    if (!bridgeAllowed(computerIndex)) {         // see requestHostNetInfo()
        emit appStoresReceived(computerIndex, QVariantMap());
        return;
    }

    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return;

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);

    QString address = computer->activeAddress.address();
    if (address.isEmpty()) {
        emit appStoresReceived(computerIndex, QVariantMap());
        return;
    }

    // Capture the UUID (stable across model resets) for cache keying, and bind
    // the response to this caller so concurrent requests never cross-talk.
    QString uuid = computer->uuid;
    m_streamTweakBridge.requestAppStores(address,
        [this, uuid](const QString& json) {
            QVariantMap stores;
            if (!json.isEmpty()) {
                QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
                if (doc.isObject()) {
                    QJsonObject obj = doc.object();
                    for (auto it = obj.begin(); it != obj.end(); ++it) {
                        stores[it.key()] = it.value().toString();
                    }
                }
            }

            if (!uuid.isEmpty()) {
                m_appStoresCache[uuid] = stores;
            }
            const int computerIndex = indexOfUuid(uuid);   // see requestHostNetInfo()
            if (computerIndex >= 0)
                emit appStoresReceived(computerIndex, stores);
        });
}

QVariantMap ComputerModel::getCachedAppStores(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) {
        return QVariantMap();
    }

    NvComputer* computer = m_Computers[computerIndex];
    QReadLocker lock(&computer->lock);
    return m_appStoresCache.value(computer->uuid, QVariantMap());
}

// ── Per-host streaming profiles (StreamLight 4.0.0) ──────────────────────────
int ComputerModel::hostProfileCount(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return 0;
    return HostProfileManager::get()->count(m_Computers[computerIndex]->uuid);
}

int ComputerModel::hostActiveProfile(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return -1;
    return HostProfileManager::get()->active(m_Computers[computerIndex]->uuid);
}

QString ComputerModel::hostActiveProfileName(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return QString();
    auto* m = HostProfileManager::get();
    const QString uuid = m_Computers[computerIndex]->uuid;
    int a = m->active(uuid);
    return a >= 0 ? m->name(uuid, a) : QString();
}

void ComputerModel::setHostActiveProfile(int computerIndex, int slot)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    HostProfileManager::get()->setActive(m_Computers[computerIndex]->uuid, slot);
    QModelIndex idx = index(computerIndex, 0);
    emit dataChanged(idx, idx, { ProfileCountRole, ActiveProfileSlotRole, ActiveProfileNameRole });
}

void ComputerModel::cycleHostProfile(int computerIndex, int dir)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    HostProfileManager::get()->cycle(m_Computers[computerIndex]->uuid, dir);
    QModelIndex idx = index(computerIndex, 0);
    emit dataChanged(idx, idx, { ProfileCountRole, ActiveProfileSlotRole, ActiveProfileNameRole });
}

QString ComputerModel::hostProfileName(int computerIndex, int slot) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return QString();
    return HostProfileManager::get()->name(m_Computers[computerIndex]->uuid, slot);
}

void ComputerModel::setHostProfileName(int computerIndex, int slot, const QString& name)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    HostProfileManager::get()->setName(m_Computers[computerIndex]->uuid, slot, name);
    QModelIndex idx = index(computerIndex, 0);
    emit dataChanged(idx, idx, { ProfileCountRole, ActiveProfileSlotRole, ActiveProfileNameRole });
}

QVariantMap ComputerModel::hostProfileSettings(int computerIndex, int slot) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return QVariantMap();
    return appOverrideToMap(HostProfileManager::get()->settings(m_Computers[computerIndex]->uuid, slot));
}

QVariantMap ComputerModel::globalValues() const
{
    return inheritedValues(StreamingPreferences::get());
}

void ComputerModel::setHostProfileSettings(int computerIndex, int slot, const QVariantMap& ov)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    HostProfileManager::get()->setSettings(m_Computers[computerIndex]->uuid, slot, appOverrideFromMap(ov));

    // ⚠️ This was the one profile mutator that told nobody. Its six siblings — setActive,
    // cycle, setName, add, remove — all emit; changing a setting *inside* the active profile
    // did not, so the card went on promising a link switch that the profile had just turned
    // off, until something unrelated (leaving the page and coming back) happened to
    // re-evaluate the binding. The slot and the name are unchanged here, but they are what
    // the QML re-reads the override on, so they are the roles to announce.
    QModelIndex idx = index(computerIndex, 0);
    emit dataChanged(idx, idx, { ProfileCountRole, ActiveProfileSlotRole, ActiveProfileNameRole });
}

int ComputerModel::addHostProfile(int computerIndex)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return -1;
    int slot = HostProfileManager::get()->add(m_Computers[computerIndex]->uuid);
    QModelIndex idx = index(computerIndex, 0);
    emit dataChanged(idx, idx, { ProfileCountRole, ActiveProfileSlotRole, ActiveProfileNameRole });
    return slot;
}

void ComputerModel::removeHostProfile(int computerIndex, int slot)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    HostProfileManager::get()->remove(m_Computers[computerIndex]->uuid, slot);
    QModelIndex idx = index(computerIndex, 0);
    emit dataChanged(idx, idx, { ProfileCountRole, ActiveProfileSlotRole, ActiveProfileNameRole });
}

void ComputerModel::moveHostProfile(int computerIndex, int from, int to)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    HostProfileManager::get()->move(m_Computers[computerIndex]->uuid, from, to);
    // The active slot number changes with a move even though the profile does not: the card's
    // badge and its settings re-read on these roles.
    QModelIndex idx = index(computerIndex, 0);
    emit dataChanged(idx, idx, { ProfileCountRole, ActiveProfileSlotRole, ActiveProfileNameRole });
}

int ComputerModel::hostProfileSortMode(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return HostProfileManager::SortCreated;
    return HostProfileManager::get()->sortMode(m_Computers[computerIndex]->uuid);
}

void ComputerModel::setHostProfileSortMode(int computerIndex, int mode)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return;
    HostProfileManager::get()->setSortMode(m_Computers[computerIndex]->uuid, mode);
    // The cycle and Home's list read the order afresh; the roles are what they re-read on.
    QModelIndex idx = index(computerIndex, 0);
    emit dataChanged(idx, idx, { ProfileCountRole, ActiveProfileSlotRole, ActiveProfileNameRole });
}

QVariantList ComputerModel::hostProfileOrder(int computerIndex) const
{
    QVariantList out;
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return out;
    const QVector<int> order = HostProfileManager::get()->order(m_Computers[computerIndex]->uuid);
    for (int s : order) out.append(s);
    return out;
}

int ComputerModel::hostProfileCreated(int computerIndex, int slot) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return slot;
    return HostProfileManager::get()->created(m_Computers[computerIndex]->uuid, slot);
}

QVariantMap ComputerModel::hostActiveOverride(int computerIndex) const
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count()) return QVariantMap();
    return appOverrideToMap(HostProfileManager::get()->activeOverride(m_Computers[computerIndex]->uuid));
}

QVariantMap ComputerModel::lastPlayedFor(int computerIndex) const
{
    QVariantMap out;
    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return out;

    NvComputer* computer = m_Computers[computerIndex];
    PlaytimeRecord rec = PlaytimeManager::get()->lastPlayedOn(computer->uuid);
    if (!rec.valid || rec.name.isEmpty())
        return out;

    /*
     * Find it in the host's current app list, by name.
     *
     * ⚠️ This lookup decides whether the game can be launched — that IS what the app list
     * means, since it is the list the server accepts launches from. A game uninstalled on the
     * host disappears from apps.json at the next sync (SunshineSync removes managed entries
     * whose games are gone), and from here with it. Until 7.0.0 the block was then not drawn
     * at all; now it stays, with "available" false, and the card greys Play out and
     * keeps the pad off it (09/10/2026): the record is still yours, only the launch is gone.
     *
     * ⚠️ By name and not by rec.appId, even though we stored one: ids move when the host
     * rebuilds apps.json, and for StreamTweak-managed entries the id is derived from the
     * lowercased name, so a corrected title changes it. The name is what the record is keyed
     * on everywhere else.
     */
    int appId = 0;
    bool found = false;
    {
        QReadLocker lock(&computer->lock);
        for (const NvApp& app : computer->appList) {
            if (app.name.compare(rec.name, Qt::CaseInsensitive) == 0) {
                appId = app.id;
                found = true;
                break;
            }
        }
    }

    // Gone from the host: its artwork is looked up under the id it last had, which is still
    // the name of the file in the cache if it was ever drawn.
    if (!found)
        appId = rec.appId;
    out[QStringLiteral("available")] = found;

    // ⚠️ The name, and no app id. The id was handed out here and nothing ever read it: the
    // launch goes through indexOfAppNamed() because the model works in names, and the id is
    // a hint that goes stale when the host rebuilds apps.json. A field nobody consumes is a
    // field that starts lying without anyone noticing.
    out[QStringLiteral("name")] = rec.name;

    // The artwork this client already pulled from the host, at full size. cachedBoxArt()
    // never fetches: an empty answer means "not on disk", and the placeholder every other
    // screen uses stands in — there is no second placeholder to invent.
    QUrl cover = BoxArtManager::cachedBoxArt(computer, appId);
    out[QStringLiteral("cover")] = cover.isEmpty()
                                   ? QStringLiteral("qrc:/res/no_app_image.png")
                                   : cover.toString();

    /*
     * ⚠️ No "store" field, deliberately. It was here briefly, read from the APPSTORES cache,
     * and went with the badge when the Home card dropped it: the room is worth more to the
     * artwork on a card that shows one game.
     *
     * Putting it back means putting all three pieces back — this lookup, a
     * requestAppStores() when the host is authorised (only the host page asks otherwise, so
     * a card drawn before you ever opened the library would have no name to match), and a
     * re-read when the map lands, since it arrives after this record has been read.
     */
    out[QStringLiteral("totalSeconds")] = (qint64)rec.totalSeconds;
    out[QStringLiteral("total")]        = PlaytimeManager::formatDuration(rec.totalSeconds);
    out[QStringLiteral("sessions")]     = rec.sessionCount;
    out[QStringLiteral("lastSession")]  = rec.lastSessionSeconds > 0
                                          ? PlaytimeManager::formatDuration(rec.lastSessionSeconds)
                                          : QString();
    out[QStringLiteral("lastPlayed")]   = rec.lastPlayed.isValid()
                                          ? rec.lastPlayed.toLocalTime().toString(Qt::ISODate)
                                          : QString();
    out[QStringLiteral("ago")]          = formatAgo(rec.lastPlayed);

    out[QStringLiteral("fpsAvg")]    = rec.lastFpsAvg;
    out[QStringLiteral("targetFps")] = rec.lastTargetFps;
    out[QStringLiteral("dropsPct")]  = rec.lastDropsPct;

    return out;
}

QVariantMap ComputerModel::runningAppFor(int computerIndex) const
{
    QVariantMap out;
    if (computerIndex < 0 || computerIndex >= m_Computers.count())
        return out;

    NvComputer* computer = m_Computers[computerIndex];

    QString name;
    int appId = 0;
    {
        QReadLocker lock(&computer->lock);
        // ⚠️ Online first: currentGameId is whatever the last serverinfo said, and a host that
        // has since gone away would otherwise keep offering to resume a session it cannot hold.
        if (computer->state != NvComputer::CS_ONLINE || computer->currentGameId == 0)
            return out;
        for (const NvApp& app : computer->appList) {
            if (app.id == computer->currentGameId) {
                name = app.name;
                appId = app.id;
                break;
            }
        }
    }

    if (name.isEmpty())
        return out;

    out[QStringLiteral("name")] = name;
    out[QStringLiteral("id")] = appId;
    // Same artwork rule as lastPlayedFor(): the cache only, never a fetch, and the shared
    // placeholder when the picture is not on disk.
    QUrl cover = BoxArtManager::cachedBoxArt(computer, appId);
    out[QStringLiteral("cover")] = cover.isEmpty()
                                   ? QStringLiteral("qrc:/res/no_app_image.png")
                                   : cover.toString();
    return out;
}

QString ComputerModel::libraryCover(int computerIndex, const QString& name)
{
    if (computerIndex < 0 || computerIndex >= m_Computers.count() || name.isEmpty())
        return QString();

    NvComputer* computer = m_Computers[computerIndex];
    NvApp found;
    {
        QReadLocker lock(&computer->lock);
        for (const NvApp& app : computer->appList) {
            if (app.name.compare(name, Qt::CaseInsensitive) == 0) {
                found = app;
                break;
            }
        }
    }
    if (found.id == 0)
        return QString();

    // The same manager the host page uses: the file on disk when there is one, a download
    // otherwise. Its placeholder is not passed on — the tab has its own tile with the name.
    QUrl cover = m_BoxArtManager.loadBoxArt(computer, found);
    return cover.scheme() == QStringLiteral("qrc") ? QString() : cover.toString();
}

QString ComputerModel::formatAgo(const QDateTime& utcStamp)
{
    if (!utcStamp.isValid())
        return QString();

    // Same vocabulary the host's own LASTSESSION reply used, so the card reads the way it
    // always has even though nothing about it comes from the host any more.
    const qint64 mins = utcStamp.secsTo(QDateTime::currentDateTimeUtc()) / 60;

    if (mins < 1)   return QObject::tr("just now");
    if (mins < 60)  return QObject::tr("%1 min ago").arg(mins);

    const qint64 hours = mins / 60;
    if (hours < 24) return QObject::tr("%1 h ago").arg(hours);

    const qint64 days = hours / 24;
    if (days == 1)  return QObject::tr("yesterday");
    if (days < 30)  return QObject::tr("%1 days ago").arg(days);

    // Past a month the exact figure stops meaning anything — what matters is that it has
    // been a while.
    const qint64 months = days / 30;
    return months <= 1 ? QObject::tr("a month ago") : QObject::tr("%1 months ago").arg(months);
}

#include "computermodel.moc"
