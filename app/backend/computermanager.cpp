#include "computermanager.h"
#include "boxartmanager.h"
#include "nvhttp.h"
#include "nvpairingmanager.h"
#include "../settings/appsettings.h"
#include "../settings/playtime.h"

#include <Limelight.h>
#include <QtEndian>

#include <QThread>
#include <QThreadPool>
#include <QCoreApplication>
#include <QRandomGenerator>

#define SER_HOSTS "hosts"
#define SER_HOSTS_BACKUP "hostsbackup"

class PcMonitorThread : public QThread
{
    Q_OBJECT

#define TRIES_BEFORE_OFFLINING 2
#define POLLS_PER_APPLIST_FETCH 10

public:
    PcMonitorThread(NvComputer* computer)
        : m_Computer(computer)
    {
        setObjectName("Polling thread for " + computer->name);
    }

private:
    bool tryPollComputer(QNetworkAccessManager* nam, NvAddress address, bool& changed)
    {
        NvHTTP http(address, 0, m_Computer->serverCert, !m_Computer->isNvidiaServerSoftware, nam);

        QString serverInfo;
        try {
            serverInfo = http.getServerInfo(NvHTTP::NvLogLevel::NVLL_NONE, true);
        } catch (...) {
            return false;
        }

        // NB: this constructor sits OUTSIDE the try above — upstream shape, kept — so an
        // exception here escapes the polling thread entirely rather than returning false.
        NvComputer newState(http, serverInfo);

        // Ensure the machine that responded is the one we intended to contact
        if (m_Computer->uuid != newState.uuid) {
            qInfo() << "Found unexpected PC" << newState.name << "looking for" << m_Computer->name;
            return false;
        }

        changed = m_Computer->update(newState);
        return true;
    }

    bool updateAppList(QNetworkAccessManager* nam, bool& changed)
    {
        NvHTTP http(m_Computer, nam);

        QVector<NvApp> appList;

        try {
            appList = http.getAppList();
            if (appList.isEmpty()) {
                return false;
            }
        } catch (...) {
            return false;
        }

        QWriteLocker lock(&m_Computer->lock);
        changed = m_Computer->updateAppList(appList);
        return true;
    }

    void run() override
    {
        // Reduce the power and performance impact of our
        // computer status polling while it's running.
        setPriority(QThread::LowPriority);
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        setServiceLevel(QThread::QualityOfService::Eco);
#endif

        // Share the QNetworkAccessManager to conserve resources when polling.
        // Each instance creates a worker thread, so sharing them ensures that
        // we are not spamming a new thread for every single polling attempt.
        //
        // Since QThread inherit the priority of the current thread, this also
        // ensures that the NAM's worker thread will inherit our lower priority.
        QNetworkAccessManager nam;

        // Always fetch the applist the first time
        int pollsSinceLastAppListFetch = POLLS_PER_APPLIST_FETCH;
        while (!isInterruptionRequested()) {
            // Put to sleep by this client (NvComputer::heldAsleep): not one packet until Wake.
            // A serverinfo poll is a TCP connection, and its SYN is exactly what a sleeping NIC
            // with "wake on pattern match" wakes up for. The host is shown offline meanwhile.
            bool held;
            {
                QReadLocker lock(&m_Computer->lock);
                held = m_Computer->heldAsleep;
            }
            if (held) {
                bool changedToOffline = false;
                {
                    QWriteLocker lock(&m_Computer->lock);
                    if (m_Computer->state != NvComputer::CS_OFFLINE) {
                        qInfo() << m_Computer->name << "is held asleep: not polling it until Wake";
                        m_Computer->state = NvComputer::CS_OFFLINE;
                        changedToOffline = true;
                    }
                }
                if (changedToOffline) {
                    emit computerStateChanged(m_Computer);
                }
                for (int i = 0; i < 10 && !isInterruptionRequested(); i++) {
                    QThread::msleep(100);
                }
                continue;
            }

            bool stateChanged = false;
            bool online = false;
            bool wasOnline = m_Computer->state == NvComputer::CS_ONLINE;
            for (int i = 0; i < (wasOnline ? TRIES_BEFORE_OFFLINING : 1) && !online; i++) {
                for (auto& address : m_Computer->uniqueAddresses()) {
                    if (isInterruptionRequested()) {
                        return;
                    }

                    if (tryPollComputer(&nam, address, stateChanged)) {
                        if (!wasOnline) {
                            qInfo() << m_Computer->name << "is now online at" << m_Computer->activeAddress.toString();
                        }
                        online = true;
                        break;
                    }
                }
            }

            // LAN-preferred recovery: if we came online over the Tailscale endpoint but a
            // LAN address is known, probe it and switch back when it answers. Tailscale
            // reaches the host from everywhere (including at home), so the "first address
            // that answers wins" poller above would otherwise stay pinned to the slower
            // 100.x path until an app restart. Skipped when the user explicitly forced
            // Tailscale for this host (Open on Tailscale) or for pinned legacy clones.
            // Reading the fields without a lock is safe here for the same reason as the
            // offline check below: we're on the only thread that writes them.
            //
            // ⚠️ The last condition is a guard, not an optimisation: if the LAN slot ever holds
            // the Tailscale address itself, the probe below "succeeds" on the address we are
            // already on, changes nothing, and logs a move back to LAN on every poll forever.
            if (online && !m_Computer->preferTailscaleAddress && !m_Computer->isAddressPinned &&
                    !m_Computer->tailscaleAddress.isNull() &&
                    m_Computer->activeAddress == m_Computer->tailscaleAddress &&
                    !m_Computer->localAddress.isNull() &&
                    m_Computer->localAddress != m_Computer->tailscaleAddress) {
                bool lanChanged = false;
                if (tryPollComputer(&nam, m_Computer->localAddress, lanChanged)) {
                    stateChanged |= lanChanged;
                    qInfo() << m_Computer->name << "moved from Tailscale back to LAN at"
                            << m_Computer->activeAddress.toString();
                }
            }

            // Check if we failed after all retry attempts.
            if (!online) {
                QWriteLocker lock(&m_Computer->lock);
                if (m_Computer->state != NvComputer::CS_OFFLINE) {
                    qInfo() << m_Computer->name << "is now offline";
                    m_Computer->state = NvComputer::CS_OFFLINE;
                    stateChanged = true;
                }
            }

            // Grab the applist if it's empty or it's been long enough that we need to refresh
            pollsSinceLastAppListFetch++;
            if (m_Computer->state == NvComputer::CS_ONLINE &&
                    m_Computer->pairState == NvComputer::PS_PAIRED &&
                    (m_Computer->appList.isEmpty() || pollsSinceLastAppListFetch >= POLLS_PER_APPLIST_FETCH)) {
                // Notify prior to the app list poll since it may take a while, and we don't
                // want to delay onlining of a machine, especially if we already have a cached list.
                if (stateChanged) {
                    emit computerStateChanged(m_Computer);
                    stateChanged = false;
                }

                if (updateAppList(&nam, stateChanged)) {
                    pollsSinceLastAppListFetch = 0;
                }
            }

            if (stateChanged) {
                // Tell anyone listening that we've changed state
                emit computerStateChanged(m_Computer);
            }

            // Wait a bit to poll again, but do it in 100 ms chunks
            // so we can be interrupted reasonably quickly.
            // FIXME: QWaitCondition would be better.
            for (int i = 0; i < 30 && !isInterruptionRequested(); i++) {
                QThread::msleep(100);
            }
        }
    }

signals:
   void computerStateChanged(NvComputer* computer);

private:
    NvComputer* m_Computer;
};

ComputerManager::ComputerManager(StreamingPreferences* prefs)
    : m_Prefs(prefs),
      m_PollingRef(0),
      m_MdnsBrowser(nullptr),
      m_NeedsDelayedFlush(false)
{
    QSettings settings;

    // If there's a hosts backup copy, we must have failed to commit
    // a previous update before exiting. Restore the backup now.
    int hosts = settings.beginReadArray(SER_HOSTS_BACKUP);
    if (hosts == 0) {
        // If there's no host backup, read from the primary location.
        settings.endArray();
        hosts = settings.beginReadArray(SER_HOSTS);
    }

    // Inflate our hosts from QSettings
    bool anyHostMigrated = false;
    for (int i = 0; i < hosts; i++) {
        settings.setArrayIndex(i);
        NvComputer* computer = new NvComputer(settings);
        const QString key = computer->storageKey();
        m_KnownHosts[key] = computer;
        // NB: this snapshot is taken AFTER the constructor's address migration, so a
        // migrated host compares equal to it and saveHost() will never write the repair
        // out. That is why the flag below exists — see NvComputer::migratedOnLoad.
        m_LastSerializedHosts[key] = *computer;
        anyHostMigrated |= computer->migratedOnLoad;
    }
    settings.endArray();

    // 9.0.0 (03/12/2026): no more fetch of Moonlight's compatibility list (moonlight-stream.org/
    // compatibility/v1) - a GeForce Experience version ceiling, 99.99.99.99 at the time, that a host
    // of the Sunshine family (which reports "7.1.431") could never pass; a request to a third party
    // at every start for nothing. The key it cached goes too.
    settings.remove(QStringLiteral("latestsupportedversion-v1"));

    // Start the delayed flush thread to handle saveHosts() calls
    m_DelayedFlushThread = new DelayedFlushThread(this);
    m_DelayedFlushThread->start();

    // Migration: older builds stored the host's Tailscale endpoint as a separate
    // cloned tile ("<uuid>#tailscale", aliasSuffix "tailscale"). Fold each clone's
    // address into its parent's tailscaleAddress and drop the clone so a single
    // unified tile remains. Runs before any worker thread touches the map, so no
    // locking is required.
    {
        QList<QString> cloneKeys;
        for (auto it = m_KnownHosts.constBegin(); it != m_KnownHosts.constEnd(); ++it) {
            if (it.value()->aliasSuffix == QStringLiteral("tailscale")) {
                cloneKeys.append(it.key());
            }
        }
        for (const auto& cloneKey : cloneKeys) {
            NvComputer* clone = m_KnownHosts.value(cloneKey);
            NvComputer* parent = m_KnownHosts.value(clone->uuid);  // bare uuid = parent
            if (parent != nullptr && parent != clone) {
                NvAddress ts = !clone->manualAddress.isNull() ? clone->manualAddress
                                                              : clone->activeAddress;
                if (!ts.isNull()) {
                    parent->tailscaleAddress = ts;
                }
            }
            m_KnownHosts.remove(cloneKey);
            m_LastSerializedHosts.remove(cloneKey);
            delete clone;
        }
        if (!cloneKeys.isEmpty()) {
            saveHosts();
        }
    }

    // Migration: write out any address repair the NvComputer constructors performed. This
    // has to be an unconditional saveHosts() and not saveHost(), because saveHost() decides
    // by comparing against m_LastSerializedHosts — which was seeded from the already-repaired
    // copies a few lines above and therefore always matches. Same shape as the clone
    // migration directly above, and placed here for the same reason: after the flush thread
    // is running, so the request is not dropped.
    if (anyHostMigrated) {
        saveHosts();
    }

    // To quit in a timely manner, we must block additional requests
    // after we receive the aboutToQuit() signal. This is necessary
    // because NvHTTP uses aboutToQuit() to abort requests in progress
    // while quitting, however this is a one time signal - additional
    // requests would not be aborted and block termination.
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &ComputerManager::handleAboutToQuit);
}

ComputerManager::~ComputerManager()
{
    // Stop the delayed flush thread before acquiring the lock in write mode
    // to avoid deadlocking with a flush that needs the lock in read mode.
    {
        // Wake the delayed flush thread
        m_DelayedFlushThread->requestInterruption();
        m_DelayedFlushCondition.wakeOne();

        // Wait for it to terminate (and finish any pending flush)
        m_DelayedFlushThread->wait();
        delete m_DelayedFlushThread;

        // Delayed flushes should have completed by now
        Q_ASSERT(!m_NeedsDelayedFlush);
    }

    QWriteLocker lock(&m_Lock);

    // Delete machines that haven't been resolved yet
    while (!m_PendingResolution.isEmpty()) {
        MdnsPendingComputer* computer = m_PendingResolution.first();
        delete computer;
        m_PendingResolution.removeFirst();
    }

    // Delete the browser to stop discovery
    delete m_MdnsBrowser;
    m_MdnsBrowser = nullptr;

    // Interrupt polling
    for (ComputerPollingEntry* entry : std::as_const(m_PollEntries)) {
        entry->interrupt();
    }

    // Delete all polling entries (and associated threads)
    for (ComputerPollingEntry* entry : std::as_const(m_PollEntries)) {
        delete entry;
    }

    // Destroy all NvComputer objects now that polling is halted
    for (NvComputer* computer : std::as_const(m_KnownHosts)) {
        delete computer;
    }
}

void DelayedFlushThread::run() {
    for (;;) {
        // Wait for a delayed flush request or an interruption
        {
            QMutexLocker locker(&m_ComputerManager->m_DelayedFlushMutex);

            while (!QThread::currentThread()->isInterruptionRequested() && !m_ComputerManager->m_NeedsDelayedFlush) {
                m_ComputerManager->m_DelayedFlushCondition.wait(&m_ComputerManager->m_DelayedFlushMutex);
            }

            // Bail without flushing if we woke up for an interruption alone.
            // If we have both an interruption and a flush request, do the flush.
            if (!m_ComputerManager->m_NeedsDelayedFlush) {
                Q_ASSERT(QThread::currentThread()->isInterruptionRequested());
                break;
            }

            // Reset the delayed flush flag to ensure any racing saveHosts() call will set it again
            m_ComputerManager->m_NeedsDelayedFlush = false;

            // Update the last serialized hosts map under the delayed flush mutex
            m_ComputerManager->m_LastSerializedHosts.clear();
            for (const NvComputer* computer : std::as_const(m_ComputerManager->m_KnownHosts)) {
                // Copy the current state of the NvComputer to allow us to check later if we need
                // to serialize it again when attribute updates occur.
                QReadLocker computerLock(&computer->lock);
                m_ComputerManager->m_LastSerializedHosts[computer->storageKey()] = *computer;
            }
        }

        // Perform the flush
        {
            QSettings settings;

            // First, write to the backup location
            settings.beginWriteArray(SER_HOSTS_BACKUP);
            {
                QReadLocker lock(&m_ComputerManager->m_Lock);
                int i = 0;
                for (const NvComputer* computer : std::as_const(m_ComputerManager->m_KnownHosts)) {
                    settings.setArrayIndex(i++);
                    computer->serialize(settings, false);
                }
            }
            settings.endArray();

            // Next, write to the primary location
            settings.remove(SER_HOSTS);
            settings.beginWriteArray(SER_HOSTS);
            {
                QReadLocker lock(&m_ComputerManager->m_Lock);
                int i = 0;
                for (const NvComputer* computer : std::as_const(m_ComputerManager->m_KnownHosts)) {
                    settings.setArrayIndex(i++);
                    computer->serialize(settings, true);
                }
            }
            settings.endArray();

            // Finally, delete the backup copy
            settings.remove(SER_HOSTS_BACKUP);
        }
    }
}

void ComputerManager::saveHosts()
{
    Q_ASSERT(m_DelayedFlushThread != nullptr && m_DelayedFlushThread->isRunning());

    // Punt to a worker thread because QSettings on macOS can take ages (> 500 ms)
    // to persist our host list to disk (especially when a host has a bunch of apps).
    QMutexLocker locker(&m_DelayedFlushMutex);
    m_NeedsDelayedFlush = true;
    m_DelayedFlushCondition.wakeOne();
}

QHostAddress ComputerManager::getBestGlobalAddressV6(QVector<QHostAddress> &addresses)
{
    for (const QHostAddress& address : addresses) {
        if (address.protocol() == QAbstractSocket::IPv6Protocol) {
            if (address.isInSubnet(QHostAddress("fe80::"), 10)) {
                // Link-local
                continue;
            }

            if (address.isInSubnet(QHostAddress("fec0::"), 10)) {
                qInfo() << "Ignoring site-local address:" << address;
                continue;
            }

            if (address.isInSubnet(QHostAddress("fc00::"), 7)) {
                qInfo() << "Ignoring ULA:" << address;
                continue;
            }

            if (address.isInSubnet(QHostAddress("2002::"), 16)) {
                qInfo() << "Ignoring 6to4 address:" << address;
                continue;
            }

            if (address.isInSubnet(QHostAddress("2001::"), 32)) {
                qInfo() << "Ignoring Teredo address:" << address;
                continue;
            }

            return address;
        }
    }

    return QHostAddress();
}

void ComputerManager::startPolling()
{
    QWriteLocker lock(&m_Lock);

    if (++m_PollingRef > 1) {
        return;
    }

    if (m_Prefs->enableMdns) {
        // Start an MDNS query for GameStream hosts
        m_MdnsServer.reset(new QMdnsEngine::Server());
        m_MdnsBrowser = new QMdnsEngine::Browser(m_MdnsServer.data(), "_nvstream._tcp.local.");
        connect(m_MdnsBrowser, &QMdnsEngine::Browser::serviceAdded,
                this, [this](const QMdnsEngine::Service& service) {
            qInfo() << "Discovered mDNS host:" << service.hostname();

            MdnsPendingComputer* pendingComputer = new MdnsPendingComputer(m_MdnsServer, service);
            connect(pendingComputer, &MdnsPendingComputer::resolvedHost,
                    this, &ComputerManager::handleMdnsServiceResolved);
            m_PendingResolution.append(pendingComputer);
        });
    }
    else {
        qWarning() << "mDNS is disabled by user preference";
    }

    // Start polling threads for each known host
    QMapIterator<QString, NvComputer*> i(m_KnownHosts);
    while (i.hasNext()) {
        i.next();
        startPollingComputer(i.value());
    }
}

// Must hold m_Lock for write
void ComputerManager::startPollingComputer(NvComputer* computer)
{
    if (m_PollingRef == 0) {
        return;
    }

    ComputerPollingEntry* pollingEntry;

    const QString pollKey = computer->storageKey();
    if (!m_PollEntries.contains(pollKey)) {
        pollingEntry = m_PollEntries[pollKey] = new ComputerPollingEntry();
    }
    else {
        pollingEntry = m_PollEntries[pollKey];
    }

    if (!pollingEntry->isActive()) {
        PcMonitorThread* thread = new PcMonitorThread(computer);
        connect(thread, &PcMonitorThread::computerStateChanged,
                this, &ComputerManager::handleComputerStateChanged);
        pollingEntry->setActiveThread(thread);
        thread->start();
    }
}

void ComputerManager::handleMdnsServiceResolved(MdnsPendingComputer* computer,
                                                QVector<QHostAddress>& addresses)
{
    // ⚠️ An mDNS answer can come from the resolver's cache as well as from the host, and
    // following it up means a serverinfo request — a TCP connection — to that address. For a
    // host this client put to sleep that would be the very packet that wakes it, so answers
    // pointing at a held host are dropped here. The host comes back through Wake.
    {
        QReadLocker lock(&m_Lock);
        for (NvComputer* known : std::as_const(m_KnownHosts)) {
            bool held;
            {
                QReadLocker cLock(&known->lock);
                held = known->heldAsleep;
            }
            // uniqueAddresses() takes the lock itself: not while we hold it.
            if (!held) {
                continue;
            }
            for (const NvAddress& a : known->uniqueAddresses()) {
                for (const QHostAddress& resolved : std::as_const(addresses)) {
                    if (a.address() == resolved.toString()) {
                        m_PendingResolution.removeOne(computer);
                        computer->deleteLater();
                        return;
                    }
                }
            }
        }
    }

    QHostAddress v6Global = getBestGlobalAddressV6(addresses);
    bool added = false;

    // Add the host using the IPv4 address.
    //
    // ⚠️ Not simply the first IPv4 in the list. A host running Tailscale announces its 100.x
    // interface address alongside the LAN one, in no guaranteed order, and taking whichever
    // came first could file the Tailscale address as the host's LAN address — which then
    // answers from everywhere and pins the poller to the slow path (the §34 bug, reached
    // through mDNS instead of serverinfo). Prefer a real LAN address; a Tailscale-range one
    // is used only when it is all the host offered, and PendingAddTask then routes it into
    // the Tailscale slot rather than the LAN one.
    QHostAddress chosenV4;
    for (const QHostAddress& address : std::as_const(addresses)) {
        if (address.protocol() != QAbstractSocket::IPv4Protocol || address.isLoopback()) {
            continue;
        }
        if (NvAddress(address, computer->port()).isTailscaleRange()) {
            if (chosenV4.isNull()) {
                chosenV4 = address;
            }
            continue;
        }
        chosenV4 = address;
        break;
    }
    if (!chosenV4.isNull()) {
        // NB: We don't just call addNewHost() here with v6Global because the IPv6
        // address may not be reachable (if the user hasn't installed the IPv6 helper yet
        // or if this host lacks outbound IPv6 capability). We want to add IPv6 even if
        // it's not currently reachable.
        addNewHost(NvAddress(chosenV4, computer->port()),
                   true, computer->hostname(),
                   NvAddress(v6Global, computer->port()));
        added = true;
    }

    if (!added) {
        // If we get here, there wasn't an IPv4 address so we'll do it v6-only
        for (const QHostAddress& address : std::as_const(addresses)) {
            if (address.protocol() == QAbstractSocket::IPv6Protocol) {
                // Use a link-local or site-local address for the "local address"
                if (address.isInSubnet(QHostAddress("fe80::"), 10) ||
                        address.isInSubnet(QHostAddress("fec0::"), 10) ||
                        address.isInSubnet(QHostAddress("fc00::"), 7)) {
                    addNewHost(NvAddress(address, computer->port()),
                               true, computer->hostname(),
                               NvAddress(v6Global, computer->port()));
                    break;
                }
            }
        }
    }

    m_PendingResolution.removeOne(computer);
    computer->deleteLater();
}

void ComputerManager::saveHost(NvComputer *computer)
{
    // Keyed by storageKey(), which is what populates the map — `uuid` alone misses for any
    // host carrying an aliasSuffix, and a miss returns a default-constructed NvComputer that
    // never compares equal, so every state change queued a pointless flush.
    //
    // Taken BEFORE the read lock below on purpose: storageKey() acquires that same lock, and
    // nesting it under a held one risks stalling behind a queued writer.
    const QString key = computer->storageKey();

    // If no serializable properties changed, don't bother saving hosts
    QMutexLocker lock(&m_DelayedFlushMutex);
    QReadLocker computerLock(&computer->lock);
    if (!m_LastSerializedHosts.value(key).isEqualSerialized(*computer)) {
        // Queue a request for a delayed flush to QSettings outside of the lock
        computerLock.unlock();
        lock.unlock();
        saveHosts();
    }
}

void ComputerManager::handleComputerStateChanged(NvComputer* computer)
{
    emit computerStateChanged(computer);

    if (computer->pendingQuit && computer->currentGameId == 0) {
        computer->pendingQuit = false;
        emit quitAppCompleted(QVariant());
    }

    // Save updates to this host
    saveHost(computer);
}

QVector<NvComputer*> ComputerManager::getComputers()
{
    QReadLocker lock(&m_Lock);

    // Return a sorted host list
    auto hosts = QVector<NvComputer*>::fromList(m_KnownHosts.values());
    std::stable_sort(hosts.begin(), hosts.end(), [](const NvComputer* host1, const NvComputer* host2) {
        return host1->name.toLower() < host2->name.toLower();
    });
    return hosts;
}

class DeferredHostDeletionTask : public QRunnable
{
public:
    DeferredHostDeletionTask(ComputerManager* cm, NvComputer* computer)
        : m_Computer(computer),
          m_ComputerManager(cm) {}

    void run()
    {
        ComputerPollingEntry* pollingEntry;
        QString orphanedUuid;

        // Only do the minimum amount of work while holding the writer lock.
        // We must release it before calling saveHosts().
        {
            QWriteLocker lock(&m_ComputerManager->m_Lock);

            const QString delKey = m_Computer->storageKey();
            pollingEntry = m_ComputerManager->m_PollEntries.take(delKey);

            m_ComputerManager->m_KnownHosts.remove(delKey);

            // Streaming profiles and per-game overrides are keyed by UUID, while hosts are
            // keyed by storage key — so a legacy alias clone shares its uuid with the entry
            // it was cloned from. Disown those records only once nothing refers to the uuid
            // any more, or deleting one of a pair would take the survivor's settings with it.
            const QString uuid = m_Computer->uuid;
            bool stillReferenced = false;
            for (NvComputer* other : std::as_const(m_ComputerManager->m_KnownHosts)) {
                if (other->uuid == uuid) {
                    stillReferenced = true;
                    break;
                }
            }
            if (!stillReferenced) {
                orphanedUuid = uuid;
            }
        }

        // Persist the new host list with this computer deleted
        m_ComputerManager->saveHosts();

        // Delete the polling entry first. This will stop all polling threads too.
        delete pollingEntry;

        // Delete cached box art
        BoxArtManager::deleteBoxArt(m_Computer);

        // …and the settings that hung off this host. Box art was already cleaned up here;
        // profiles and per-game overrides were not, so every host ever deleted left its
        // settings behind permanently — unreachable, because the only key that could find
        // them again was the uuid that just went away.
        if (!orphanedUuid.isEmpty()) {
            HostProfileManager::get()->forgetHost(orphanedUuid);
            AppSettingsManager::get()->forgetHost(orphanedUuid);
            // Play time is keyed by uuid like the two above, so deleting a host takes its
            // hours with it. The guard that matters is the same one: orphanedUuid is only
            // set once nothing refers to the uuid any more, so removing a Tailscale clone
            // and keeping the LAN tile leaves the record where it is.
            PlaytimeManager::get()->forgetHost(orphanedUuid);
        }

        // Finally, delete the computer itself. This must be done
        // last because the polling thread might be using it.
        delete m_Computer;
    }

private:
    NvComputer* m_Computer;
    ComputerManager* m_ComputerManager;
};

void ComputerManager::deleteHost(NvComputer* computer)
{
    // Punt to a worker thread to avoid stalling the
    // UI while waiting for the polling thread to die
    QThreadPool::globalInstance()->start(new DeferredHostDeletionTask(this, computer));
}

void ComputerManager::renameHost(NvComputer* computer, QString name)
{
    {
        QWriteLocker lock(&computer->lock);

        computer->name = name;
        computer->hasCustomName = true;
    }

    // Notify the UI of the state change
    handleComputerStateChanged(computer);
}

void ComputerManager::clientSideAttributeUpdated(NvComputer* computer)
{
    // Notify the UI of the state change
    handleComputerStateChanged(computer);
}

void ComputerManager::handleAboutToQuit()
{
    QReadLocker lock(&m_Lock);

    // Interrupt polling threads immediately, so they
    // avoid making additional requests while quitting
    for (ComputerPollingEntry* entry : std::as_const(m_PollEntries)) {
        entry->interrupt();
    }
}

class PendingPairingTask : public QObject, public QRunnable
{
    Q_OBJECT

public:
    PendingPairingTask(ComputerManager* computerManager, NvComputer* computer, QString pin)
        : m_ComputerManager(computerManager),
          m_Computer(computer),
          m_Pin(pin)
    {
        connect(this, &PendingPairingTask::pairingCompleted,
                computerManager, &ComputerManager::pairingCompleted);
    }

signals:
    void pairingCompleted(NvComputer* computer, QString error);

private:
    void run()
    {
        NvPairingManager pairingManager(m_Computer);

        try {
           NvPairingManager::PairState result = pairingManager.pair(m_Computer->appVersion, m_Pin, m_Computer->serverCert);
           switch (result)
           {
           case NvPairingManager::PairState::PIN_WRONG:
               emit pairingCompleted(m_Computer, tr("The PIN from the PC didn't match. Please try again."));
               break;
           case NvPairingManager::PairState::FAILED:
               if (m_Computer->currentGameId != 0) {
                   emit pairingCompleted(m_Computer, tr("You cannot pair while a previous session is still running on the host PC. Quit any running games or reboot the host PC, then try pairing again."));
               }
               else {
                   emit pairingCompleted(m_Computer, tr("Pairing failed. Please try again."));
               }
               break;
           case NvPairingManager::PairState::ALREADY_IN_PROGRESS:
               emit pairingCompleted(m_Computer, tr("Another pairing attempt is already in progress."));
               break;
           case NvPairingManager::PairState::PAIRED:
               // Persist the newly pinned server certificate for this host
               m_ComputerManager->saveHost(m_Computer);

               emit pairingCompleted(m_Computer, nullptr);
               break;
           }
        } catch (const GfeHttpResponseException& e) {
            emit pairingCompleted(m_Computer, tr("GeForce Experience returned error: %1").arg(e.toQString()));
        } catch (const QtNetworkReplyException& e) {
            emit pairingCompleted(m_Computer, e.toQString());
        }
    }

    ComputerManager* m_ComputerManager;
    NvComputer* m_Computer;
    QString m_Pin;
};

void ComputerManager::pairHost(NvComputer* computer, QString pin)
{
    // Punt to a worker thread to avoid stalling the
    // UI while waiting for pairing to complete
    PendingPairingTask* pairing = new PendingPairingTask(this, computer, pin);
    QThreadPool::globalInstance()->start(pairing);
}

class PendingQuitTask : public QObject, public QRunnable
{
    Q_OBJECT

public:
    PendingQuitTask(ComputerManager* computerManager, NvComputer* computer, bool force)
        : m_Computer(computer), m_Force(force)
    {
        connect(this, &PendingQuitTask::quitAppFailed,
                computerManager, &ComputerManager::quitAppCompleted);
    }

signals:
    void quitAppFailed(QString error);

private:
    void run()
    {
        NvHTTP http(m_Computer);

        try {
            /*
             * 9.0.0 (26/11/2026): `force` sends it whatever this client last saw. The PIN
             * unlock launches its Desktop right after a wake, polling is stopped for the stream,
             * and currentGameId was still the 0 of the sleeping host when the unlock closed the
             * session — so no /cancel went out and the Desktop stayed open on the host (Vibeshine
             * log, 26/11 17:48: launch, end of stream, no cancel, two resumes after).
             */
            if (m_Force || m_Computer->currentGameId != 0) {
                if (m_Force && m_Computer->currentGameId == 0)
                    qInfo() << "[unlock] quitting the Desktop session although no app was seen running";
                http.quitApp();
            }
        } catch (const GfeHttpResponseException& e) {
            {
                QWriteLocker lock(&m_Computer->lock);
                m_Computer->pendingQuit = false;
            }
            if (e.getStatusCode() == 599) {
                // 599 is quitApp() finding the game still running after the host accepted the
                // quit. Upstream's text blamed another device for starting it; on 16/10/2026 it
                // was this PC's own Xbox app game, which the host cannot close (see session.cpp,
                // the same case at the end of a stream), so the message says only what is known.
                emit quitAppFailed(tr("The host couldn't close the game, and it is still running. "
                                      "Quit it on the host PC."));
            }
            else {
                emit quitAppFailed(e.toQString());
            }
        } catch (const QtNetworkReplyException& e) {
            {
                QWriteLocker lock(&m_Computer->lock);
                m_Computer->pendingQuit = false;
            }
            emit quitAppFailed(e.toQString());
        }
    }

    NvComputer* m_Computer;
    bool m_Force;
};

void ComputerManager::quitRunningApp(NvComputer* computer, bool force)
{
    QWriteLocker lock(&computer->lock);
    computer->pendingQuit = true;

    PendingQuitTask* quit = new PendingQuitTask(this, computer, force);
    QThreadPool::globalInstance()->start(quit);
}

void ComputerManager::stopPollingAsync()
{
    QWriteLocker lock(&m_Lock);

    Q_ASSERT(m_PollingRef > 0);
    if (--m_PollingRef > 0) {
        return;
    }

    // Delete machines that haven't been resolved yet
    while (!m_PendingResolution.isEmpty()) {
        MdnsPendingComputer* computer = m_PendingResolution.first();
        computer->deleteLater();
        m_PendingResolution.removeFirst();
    }

    // Delete the browser and server to stop discovery and refresh polling
    delete m_MdnsBrowser;
    m_MdnsBrowser = nullptr;
    m_MdnsServer.reset();

    // Interrupt all threads, but don't wait for them to terminate
    for (ComputerPollingEntry* entry : std::as_const(m_PollEntries)) {
        entry->interrupt();
    }
}

void ComputerManager::addNewHostManually(QString address)
{
    QUrl url = QUrl::fromUserInput("moonlight://" + address);
    if (url.isValid() && !url.host().isEmpty() && url.scheme() == "moonlight") {
        // If there wasn't a port specified, use the default
        addNewHost(NvAddress(url.host(), url.port(DEFAULT_HTTP_PORT)), false);
    }
    else if (QHostAddress(address).protocol() == QAbstractSocket::IPv6Protocol) {
        // The user specified an IPv6 literal without URL escaping, so use the default port
        addNewHost(NvAddress(address, DEFAULT_HTTP_PORT), false);
    }
    else {
        emit computerAddCompleted(false, false);
    }
}

class PendingAddTask : public QObject, public QRunnable
{
    Q_OBJECT

public:
    PendingAddTask(ComputerManager* computerManager, QString name, NvAddress address, NvAddress mdnsIpv6Address, bool mdns, QString aliasSuffix = QString())
        : m_ComputerManager(computerManager),
          m_Name(name),
          m_Address(address),
          m_MdnsIpv6Address(mdnsIpv6Address),
          m_Mdns(mdns),
          m_AliasSuffix(aliasSuffix),
          m_AboutToQuit(false)
    {
        connect(this, &PendingAddTask::computerAddCompleted,
                computerManager, &ComputerManager::computerAddCompleted);
        connect(this, &PendingAddTask::computerStateChanged,
                computerManager, &ComputerManager::handleComputerStateChanged);
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                this, &PendingAddTask::handleAboutToQuit);
    }

signals:
    void computerAddCompleted(QVariant success, QVariant detectedPortBlocking);

    void computerStateChanged(NvComputer* computer);

private:
    void handleAboutToQuit()
    {
        m_AboutToQuit = true;
    }

    QString fetchServerInfo(NvHTTP& http)
    {
        QString serverInfo;

        // Do nothing if we're quitting
        if (m_AboutToQuit) {
            return QString();
        }

        try {
            // There's a race condition between GameStream servers reporting presence over
            // mDNS and the HTTPS server being ready to respond to our queries. To work
            // around this issue, we will issue the request again after a few seconds if
            // we see a ServiceUnavailableError error.
            try {
                serverInfo = http.getServerInfo(NvHTTP::NVLL_VERBOSE);
            } catch (const QtNetworkReplyException& e) {
                if (e.getError() == QNetworkReply::ServiceUnavailableError) {
                    qWarning() << "Retrying request in 5 seconds after ServiceUnavailableError";
                    QThread::sleep(5);
                    serverInfo = http.getServerInfo(NvHTTP::NVLL_VERBOSE);
                    qInfo() << "Retry successful";
                }
                else {
                    // Rethrow other errors
                    throw e;
                }
            }
            return serverInfo;
        } catch (...) {
            if (!m_Mdns) {
                unsigned int portTestResult;

                if (m_ComputerManager->m_Prefs->detectNetworkBlocking) {
                    // We failed to connect to the specified PC. Let's test to make sure this network
                    // isn't blocking Moonlight, so we can tell the user about it.
                    portTestResult = LiTestClientConnectivity("qt.conntest.moonlight-stream.org", 443,
                                                              ML_PORT_FLAG_TCP_47984 | ML_PORT_FLAG_TCP_47989);
                }
                else {
                    portTestResult = 0;
                }

                emit computerAddCompleted(false, portTestResult != 0 && portTestResult != ML_TEST_RESULT_INCONCLUSIVE);
            }
            return QString();
        }
    }

    void run()
    {
        // Use the placeholder UID for the initial poll, then we'll switch to the real one if it's not GFE
        NvHTTP http(m_Address, 0, QSslCertificate(), false);

        if (m_Mdns) {
            if (m_MdnsIpv6Address.isNull()) {
                qInfo() << "Processing new PC" << m_Name << "from mDNS with local address" << m_Address.toString();
            }
            else {
                qInfo() << "Processing new PC" << m_Name << "from mDNS with local address" << m_Address.toString()
                        << "and IPv6 address" << m_MdnsIpv6Address.toString();
            }
        }
        else {
            qInfo() << "Processing new PC at" << m_Address.toString() << "from user";
        }

        // Perform initial serverinfo fetch over HTTP since we don't know which cert to use
        QString serverInfo = fetchServerInfo(http);
        if (serverInfo.isEmpty() && !m_MdnsIpv6Address.isNull()) {
            // Retry using the global IPv6 address if the IPv4 or link-local IPv6 address fails
            http.setAddress(m_MdnsIpv6Address);
            serverInfo = fetchServerInfo(http);
        }
        if (serverInfo.isEmpty()) {
            return;
        }

        // Create initial newComputer using HTTP serverinfo with no pinned cert
        NvComputer* newComputer = new NvComputer(http, serverInfo);
        http.setTrueUid(!newComputer->isNvidiaServerSoftware);

        // Tag this entry as a local clone (e.g. Tailscale dual-tile) if requested.
        // The uuid stays the real one (Moonlight protocol identity); aliasSuffix is
        // purely a StreamLight-local namespacing tag used in m_KnownHosts.
        if (!m_AliasSuffix.isEmpty()) {
            newComputer->aliasSuffix = m_AliasSuffix;
            newComputer->isAddressPinned = true;
            // Pin only the manualAddress; clear any address inferred from serverInfo
            // so the poller cannot reach the host via the parent tile's LAN endpoint.
            newComputer->localAddress = NvAddress();
            newComputer->remoteAddress = NvAddress();
            newComputer->ipv6Address = NvAddress();
            newComputer->manualAddress = m_Address;
            newComputer->activeAddress = m_Address;
            newComputer->hasCustomName = true; // preserve "<name> (Tailscale)" suffix
        }

        // Check if we have a record of this host UUID to pull the pinned cert.
        // Cert lookup intentionally uses the raw uuid (NOT storageKey) so a clone
        // can inherit the parent's server certificate without a second pairing.
        NvComputer* existingComputer;
        {
            QReadLocker lock(&m_ComputerManager->m_Lock);
            existingComputer = m_ComputerManager->m_KnownHosts.value(newComputer->uuid);
            if (existingComputer == nullptr && !m_AliasSuffix.isEmpty()) {
                // Clones are looked up by their alias-qualified key; for cert
                // sharing, walk the map to find any sibling with the same uuid.
                for (NvComputer* candidate : std::as_const(m_ComputerManager->m_KnownHosts)) {
                    if (candidate->uuid == newComputer->uuid) {
                        existingComputer = candidate;
                        break;
                    }
                }
            }
            if (existingComputer != nullptr) {
                http.setServerCert(existingComputer->serverCert);
                if (!m_AliasSuffix.isEmpty()) {
                    newComputer->serverCert = existingComputer->serverCert;
                }
            }
        }

        // Fetch serverinfo again over HTTPS with the pinned cert
        if (existingComputer != nullptr) {
            Q_ASSERT(http.httpsPort() != 0);
            serverInfo = fetchServerInfo(http);
            if (serverInfo.isEmpty()) {
                return;
            }

            // Update the polled computer with the HTTPS information
            NvComputer httpsComputer(http, serverInfo);
            newComputer->update(httpsComputer);
        }

        // Update addresses depending on the context
        if (m_Mdns) {
            // Only update local address if we actually reached the PC via this address.
            // If we reached it via the IPv6 address after the local address failed,
            // don't store the non-working local address.
            //
            // ⚠️ Same classification the serverinfo constructor applies to LocalIP
            // (nvcomputer.cpp): a Tailscale-range address goes to the Tailscale slot, never
            // the LAN one, and loopback identifies no host at all. Without it an mDNS answer
            // from the 100.x interface became localAddress while also being tailscaleAddress,
            // and the LAN-preferred recovery in PcMonitorThread "moved back to LAN" onto the
            // very same address on every poll.
            if (http.address() == m_Address) {
                if (m_Address.isTailscaleRange()) {
                    if (newComputer->tailscaleAddress.isNull()) {
                        newComputer->tailscaleAddress = m_Address;
                    }
                }
                else if (!m_Address.isLoopback()) {
                    newComputer->localAddress = m_Address;
                }
            }

            // Get the WAN IP address using STUN if we're on mDNS over IPv4
            if (QHostAddress(newComputer->localAddress.address()).protocol() == QAbstractSocket::IPv4Protocol) {
                quint32 addr;
                int err = LiFindExternalAddressIP4("stun.moonlight-stream.org", 3478, &addr);
                if (err == 0) {
                    newComputer->setRemoteAddress(QHostAddress(qFromBigEndian(addr)));
                }
                else {
                    qWarning() << "STUN failed to get WAN address:" << err;
                }
            }

            if (!m_MdnsIpv6Address.isNull()) {
                Q_ASSERT(QHostAddress(m_MdnsIpv6Address.address()).protocol() == QAbstractSocket::IPv6Protocol);
                newComputer->ipv6Address = m_MdnsIpv6Address;
            }
        }
        else {
            newComputer->manualAddress = m_Address;
        }

        QHostAddress hostAddress(m_Address.address());
        bool addressIsSiteLocalV4 =
                hostAddress.isInSubnet(QHostAddress("10.0.0.0"), 8) ||
                hostAddress.isInSubnet(QHostAddress("172.16.0.0"), 12) ||
                hostAddress.isInSubnet(QHostAddress("192.168.0.0"), 16);

        {
            // Use the alias-qualified storage key so a Tailscale clone and its
            // parent (same uuid, different aliasSuffix) bind to distinct entries.
            const QString lookupKey = newComputer->storageKey();

            // Check if this PC already exists using opportunistic read lock
            m_ComputerManager->m_Lock.lockForRead();
            NvComputer* existingComputer = m_ComputerManager->m_KnownHosts.value(lookupKey);

            // If it doesn't already exist, convert to a write lock in preparation for updating.
            //
            // NB: ComputerManager's lock protects the host map itself, not the elements inside.
            // Those are protected by their individual locks. Since we only mutate the map itself
            // when the PC doesn't exist, we need the lock in write-mode for that case only.
            if (existingComputer == nullptr) {
                m_ComputerManager->m_Lock.unlock();
                m_ComputerManager->m_Lock.lockForWrite();

                // Since we had to unlock to lock for write, someone could have raced and added
                // this PC before us. We have to check again whether it already exists.
                existingComputer = m_ComputerManager->m_KnownHosts.value(lookupKey);
            }

            if (existingComputer != nullptr) {
                // Fold it into the existing PC
                bool changed = existingComputer->update(*newComputer);
                delete newComputer;

                // Drop the lock before notifying
                m_ComputerManager->m_Lock.unlock();

                // For non-mDNS clients, let them know it succeeded
                if (!m_Mdns) {
                    emit computerAddCompleted(true, false);
                }

                // Tell our client if something changed
                if (changed) {
                    qInfo() << existingComputer->name << "is now at" << existingComputer->activeAddress.toString();
                    emit computerStateChanged(existingComputer);
                }
            }
            else {
                // Diagnostic: every host that enters the list, with the identity it entered
                // under. Two entries can only mean two different storage keys, so this says
                // in one line whether a duplicate is two uuids, an empty uuid, or an alias
                // suffix nobody should still be setting — which is not answerable from the
                // screen, and was not answerable from the stored config either.
                qInfo().nospace() << "[host-add] key=" << lookupKey
                                  << " name=" << newComputer->name
                                  << " uuid=" << newComputer->uuid
                                  << " alias=" << newComputer->aliasSuffix
                                  << " via=" << m_Address.toString()
                                  << (m_Mdns ? " [mdns]" : " [manual]")
                                  << " local=" << newComputer->localAddress.toString()
                                  << " tailscale=" << newComputer->tailscaleAddress.toString();

                // Store this in our active sets
                m_ComputerManager->m_KnownHosts[lookupKey] = newComputer;

                // Start polling if enabled (write lock required)
                m_ComputerManager->startPollingComputer(newComputer);

                // Drop the lock before notifying
                m_ComputerManager->m_Lock.unlock();

                // If this wasn't added via mDNS but it is a RFC 1918 IPv4 address and not a VPN,
                // go ahead and do the STUN request now to populate an external address.
                if (!m_Mdns && addressIsSiteLocalV4 && newComputer->getActiveAddressReachability() != NvComputer::RI_VPN) {
                    quint32 addr;
                    int err = LiFindExternalAddressIP4("stun.moonlight-stream.org", 3478, &addr);
                    if (err == 0) {
                        newComputer->setRemoteAddress(QHostAddress(qFromBigEndian(addr)));
                    }
                    else {
                        qWarning() << "STUN failed to get WAN address:" << err;
                    }
                }

                // For non-mDNS clients, let them know it succeeded
                if (!m_Mdns) {
                    emit computerAddCompleted(true, false);
                }

                // Tell our client about this new PC
                emit computerStateChanged(newComputer);
            }
        }
    }

    ComputerManager* m_ComputerManager;
    QString m_Name;
    NvAddress m_Address;
    NvAddress m_MdnsIpv6Address;
    bool m_Mdns;
    QString m_AliasSuffix;
    bool m_AboutToQuit;
};

void ComputerManager::addNewHost(NvAddress address, bool mdns, QString name, NvAddress mdnsIpv6Address, QString aliasSuffix)
{
    // Punt to a worker thread to avoid stalling the
    // UI while waiting for serverinfo query to complete
    PendingAddTask* addTask = new PendingAddTask(this, name, address, mdnsIpv6Address, mdns, aliasSuffix);
    QThreadPool::globalInstance()->start(addTask);
}

bool ComputerManager::setTailscaleAddress(QString uuid, QString tailscaleIp)
{
    if (uuid.isEmpty() || tailscaleIp.isEmpty()) {
        return false;
    }

    NvComputer* computer = nullptr;
    {
        QReadLocker lock(&m_Lock);
        // Primary tiles are keyed by the bare uuid (aliasSuffix empty).
        computer = m_KnownHosts.value(uuid);
    }
    if (computer == nullptr) {
        return false;
    }

    bool changed = false;
    {
        QWriteLocker cLock(&computer->lock);
        uint16_t port = computer->localAddress.port() != 0
                            ? computer->localAddress.port()
                            : DEFAULT_HTTP_PORT;
        NvAddress newAddr(tailscaleIp, port);
        if (computer->tailscaleAddress != newAddr) {
            computer->tailscaleAddress = newAddr;
            changed = true;
        }
    }
    if (changed) {
        saveHost(computer);
        emit computerStateChanged(computer);   // refresh the tile (badge + dual IP)
    }
    return changed;
}

bool ComputerManager::setStageBackground(QString uuid, QString imagePath, bool lightTheme)
{
    if (uuid.isEmpty()) {
        return false;
    }

    NvComputer* computer = nullptr;
    {
        QReadLocker lock(&m_Lock);
        computer = m_KnownHosts.value(uuid);
    }
    if (computer == nullptr) {
        return false;
    }

    {
        QWriteLocker cLock(&computer->lock);
        if (lightTheme) {
            computer->stageImagePathLight = imagePath;
            computer->stageImageLightSet = true;
        }
        else {
            computer->stageImagePath = imagePath;
        }
    }

    saveHost(computer);
    emit computerStateChanged(computer);
    return true;
}

bool ComputerManager::setStageBackgroundShared(QString uuid, bool shared)
{
    if (uuid.isEmpty()) {
        return false;
    }

    NvComputer* computer = nullptr;
    {
        QReadLocker lock(&m_Lock);
        computer = m_KnownHosts.value(uuid);
    }
    if (computer == nullptr) {
        return false;
    }

    {
        QWriteLocker cLock(&computer->lock);
        if (shared) {
            computer->stageImagePathLight.clear();
            computer->stageImageLightSet = false;
        }
        else if (!computer->stageImageLightSet) {
            computer->stageImagePathLight = computer->stageImagePath;
            computer->stageImageLightSet = true;
        }
    }

    saveHost(computer);
    emit computerStateChanged(computer);
    return true;
}

bool ComputerManager::setShowLastPlayed(QString uuid, bool shown)
{
    if (uuid.isEmpty()) {
        return false;
    }

    NvComputer* computer = nullptr;
    {
        QReadLocker lock(&m_Lock);
        computer = m_KnownHosts.value(uuid);
    }
    if (computer == nullptr) {
        return false;
    }

    {
        QWriteLocker cLock(&computer->lock);
        if (computer->showLastPlayed == shown) {
            return true;
        }
        computer->showLastPlayed = shown;
    }

    saveHost(computer);
    emit computerStateChanged(computer);
    return true;
}

bool ComputerManager::setHomeDim(QString uuid, int percent)
{
    if (uuid.isEmpty()) {
        return false;
    }

    NvComputer* computer = nullptr;
    {
        QReadLocker lock(&m_Lock);
        computer = m_KnownHosts.value(uuid);
    }
    if (computer == nullptr) {
        return false;
    }

    {
        QWriteLocker cLock(&computer->lock);
        computer->homeDim = percent;
    }

    saveHost(computer);
    emit computerStateChanged(computer);
    return true;
}

bool ComputerManager::setWakeMacAddress(QString uuid, QByteArray mac)
{
    if (uuid.isEmpty() || (!mac.isEmpty() && mac.size() != 6)) {
        return false;
    }

    NvComputer* computer = nullptr;
    {
        QReadLocker lock(&m_Lock);
        computer = m_KnownHosts.value(uuid);
    }
    if (computer == nullptr) {
        return false;
    }

    {
        QWriteLocker cLock(&computer->lock);
        computer->wakeMacAddress = mac;
    }

    saveHost(computer);
    emit computerStateChanged(computer);
    return true;
}

bool ComputerManager::setHeldAsleep(QString uuid, bool held)
{
    if (uuid.isEmpty()) {
        return false;
    }

    NvComputer* computer = nullptr;
    {
        QReadLocker lock(&m_Lock);
        computer = m_KnownHosts.value(uuid);
    }
    if (computer == nullptr) {
        return false;
    }

    {
        QWriteLocker cLock(&computer->lock);
        if (computer->heldAsleep == held) {
            return true;
        }
        computer->heldAsleep = held;
    }
    qInfo() << computer->name << (held ? "put to sleep by this client: held until Wake"
                                       : "no longer held asleep");

    // The polling thread notices on its next tick (within ~3 s) and marks the host offline.
    saveHost(computer);
    emit computerStateChanged(computer);
    return true;
}

bool ComputerManager::setStreamTweakEnabled(QString uuid, bool enabled)
{
    if (uuid.isEmpty()) {
        return false;
    }

    NvComputer* computer = nullptr;
    {
        QReadLocker lock(&m_Lock);
        computer = m_KnownHosts.value(uuid);
    }
    if (computer == nullptr) {
        return false;
    }

    {
        QWriteLocker cLock(&computer->lock);
        if (computer->streamTweakEnabled == enabled) {
            return true;
        }
        computer->streamTweakEnabled = enabled;
    }

    saveHost(computer);
    emit computerStateChanged(computer);
    return true;
}

QString ComputerManager::generatePinString()
{
    return QString::asprintf("%04u", QRandomGenerator::system()->bounded(10000));
}

#include "computermanager.moc"
