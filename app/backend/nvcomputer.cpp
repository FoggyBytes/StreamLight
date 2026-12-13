#include "nvcomputer.h"
#include "nvapp.h"
#include "settings/playtime.h"

#include <QUdpSocket>
#include <QHostInfo>
#include <QNetworkInterface>
#include <QNetworkProxy>

#define SER_NAME "hostname"
#define SER_UUID "uuid"
#define SER_MAC "mac"
#define SER_LOCALADDR "localaddress"
#define SER_LOCALPORT "localport"
#define SER_REMOTEADDR "remoteaddress"
#define SER_REMOTEPORT "remoteport"
#define SER_MANUALADDR "manualaddress"
#define SER_MANUALPORT "manualport"
#define SER_IPV6ADDR "ipv6address"
#define SER_IPV6PORT "ipv6port"
#define SER_APPLIST "apps"
#define SER_SRVCERT "srvcert"
#define SER_CUSTOMNAME "customname"
#define SER_NVIDIASOFTWARE "nvidiasw"
#define SER_ALIASSUFFIX "aliassuffix"
#define SER_ADDRESSPINNED "addresspinned"
#define SER_TAILSCALEADDR "tailscaleaddress"
#define SER_TAILSCALEPORT "tailscaleport"
#define SER_STAGEIMAGE "stageimage"
#define SER_STAGEIMAGE_LIGHT "stageimagelight"
// Written by 7.0.0's development builds, no longer read: removed from each host on its next save.
#define SER_STAGEPICOPACITY_OLD "stagepictureopacity"
#define SER_STAGESEED_OLD "stageseed"
#define SER_STAGEFROM_OLD "stagefrom"
#define SER_STAGETO_OLD "stageto"
// 6.0.0-8.8.x wrote "stageopacity", the card's opacity on Home (70-100). 9.0.0 has no card and
// does not write it; the host list is rewritten whole on every save (ComputerManager), so it is
// gone after the first one, and a rollback to 8.8.x reads its default (90).
// 9.0.0: how much Home's picture is darkened, 0-60 %. Absent = the default (ComputerModel).
// ⚠️ "homedim2" since 08/12/2026: Marcello wanted every host back to the new default, 0 % — the
// values saved under "homedim" are no longer read, and go with the next save of the host list.
#define SER_HOMEDIM "homedim2"
// 9.2.0 (issue #60): whether Home shows the last game played on this host. Absent = shown.
#define SER_LASTPLAYEDHOME "lastplayedhome"
#define SER_STENABLED "streamtweakenabled"
#define SER_HELDASLEEP "heldasleep"
#define SER_WAKEMAC "wakemac"

NvComputer::NvComputer(QSettings& settings)
{
    this->name = settings.value(SER_NAME).toString();
    this->uuid = settings.value(SER_UUID).toString();
    this->hasCustomName = settings.value(SER_CUSTOMNAME).toBool();
    this->macAddress = settings.value(SER_MAC).toByteArray();
    this->wakeMacAddress = settings.value(SER_WAKEMAC).toByteArray();
    this->localAddress = NvAddress(settings.value(SER_LOCALADDR).toString(),
                                   settings.value(SER_LOCALPORT, QVariant(DEFAULT_HTTP_PORT)).toUInt());
    this->remoteAddress = NvAddress(settings.value(SER_REMOTEADDR).toString(),
                                    settings.value(SER_REMOTEPORT, QVariant(DEFAULT_HTTP_PORT)).toUInt());
    this->ipv6Address = NvAddress(settings.value(SER_IPV6ADDR).toString(),
                                  settings.value(SER_IPV6PORT, QVariant(DEFAULT_HTTP_PORT)).toUInt());
    this->manualAddress = NvAddress(settings.value(SER_MANUALADDR).toString(),
                                    settings.value(SER_MANUALPORT, QVariant(DEFAULT_HTTP_PORT)).toUInt());
    // ⚠️ 8.8.3 (StreamTweak #17): up to 8.8.2 a refused TAILSCALE request stored the bridge's
    // "ERR_UNAUTHORIZED" here as if it were an address. Such a value is dropped on load, and the
    // host is saved without it at its next save. Only "ERR_" is matched: a Tailscale address can
    // legitimately be a name (a manual MagicDNS entry), and a host name never holds an underscore.
    QString tailscaleAddr = settings.value(SER_TAILSCALEADDR).toString();
    if (tailscaleAddr.startsWith(QStringLiteral("ERR_")))
        tailscaleAddr.clear();
    this->tailscaleAddress = NvAddress(tailscaleAddr,
                                       settings.value(SER_TAILSCALEPORT, QVariant(DEFAULT_HTTP_PORT)).toUInt());
    this->serverCert = QSslCertificate(settings.value(SER_SRVCERT).toByteArray());
    this->isNvidiaServerSoftware = settings.value(SER_NVIDIASOFTWARE).toBool();
    this->aliasSuffix = settings.value(SER_ALIASSUFFIX).toString();
    this->isAddressPinned = settings.value(SER_ADDRESSPINNED, false).toBool();
    this->stageImagePath = settings.value(SER_STAGEIMAGE).toString();
    // Absent until the Light theme gets a picture of its own: present-but-empty means "none".
    this->stageImageLightSet = settings.contains(SER_STAGEIMAGE_LIGHT);
    this->stageImagePathLight = settings.value(SER_STAGEIMAGE_LIGHT).toString();
    // Absent on every host saved before 9.0.0: -1, which means "use the default".
    this->homeDim        = settings.value(SER_HOMEDIM, -1).toInt();
    this->showLastPlayed = settings.value(SER_LASTPLAYEDHOME, true).toBool();
    this->heldAsleep     = settings.value(SER_HELDASLEEP, false).toBool();

    // ⚠️ Absence of the key is NOT the same as false, and reading it as false would be a
    // regression shipped in a release: everyone already using StreamTweak would upgrade and
    // silently lose link matching, the PIN unlock, the last-session panel, store badges and
    // host metrics until they found the new Settings tab.
    //
    // So a host stored by an older build is seeded from something we already know: the
    // "has this host ever answered as a StreamTweak host" key that ComputerModel has been
    // writing all along. A host that has answered starts on; anything else starts off,
    // which is exactly what a plain Sunshine box should get. Once the user touches the
    // switch the key exists and this branch never runs again for that host.
    if (settings.contains(SER_STENABLED)) {
        this->streamTweakEnabled = settings.value(SER_STENABLED).toBool();
    }
    else {
        // A separate QSettings instance on purpose: `settings` is positioned inside the
        // hosts array, so it cannot see a top-level group.
        QSettings global;
        this->streamTweakEnabled =
            !this->uuid.isEmpty() &&
            global.value(QStringLiteral("streamtweakSeen/") + this->uuid, false).toBool();
    }

    // Migration: older builds could persist a Tailscale-range IP into the LAN/remote/v6
    // slots (the host reports its Tailscale-interface IP as LocalIP when reached over
    // Tailscale). Such an address answers from everywhere, so it pinned the poller to the
    // slow 100.x path and never fell back to the real LAN — surviving restarts and only
    // fixable by typing the LAN IP by hand. Reclaim any such address into the Tailscale
    // fallback slot and clear the LAN/remote slot so route selection prefers the LAN again.
    // Pinned hosts (legacy Tailscale clones) reach the PC only through their manual
    // address, so leave them untouched.
    //
    // Loopback gets the same treatment but is DISCARDED rather than reclaimed: unlike a
    // Tailscale address it names the machine doing the asking, so it identifies no host.
    // Fresh serverinfo already rejects it, but a record written by an older build can still
    // carry one — which is precisely what a migration is for.
    //
    // `migratedOnLoad` is what makes any of this reach the disk. Without it the repair was
    // applied in memory and then immediately declared already-saved, because the loader
    // snapshots each host into m_LastSerializedHosts *after* this constructor has run: the
    // comparison that decides whether to write compared the healed value against itself and
    // always matched. The config stayed broken through every launch while the running app
    // looked correct — and a migration nobody can see finish is one that gets deleted as
    // "done" while the records it was meant to fix are all still out there.
    if (!this->isAddressPinned) {
        for (NvAddress* slot : { &this->localAddress, &this->remoteAddress, &this->ipv6Address }) {
            if (slot->isTailscaleRange()) {
                if (this->tailscaleAddress.isNull()) {
                    this->tailscaleAddress = *slot;
                }
                *slot = NvAddress();
                this->migratedOnLoad = true;
            }
            else if (slot->isLoopback()) {
                *slot = NvAddress();
                this->migratedOnLoad = true;
            }
        }
    }

    int appCount = settings.beginReadArray(SER_APPLIST);
    this->appList.reserve(appCount);
    for (int i = 0; i < appCount; i++) {
        settings.setArrayIndex(i);

        NvApp app(settings);
        this->appList.append(app);
    }
    settings.endArray();
    sortAppList();

    this->currentGameId = 0;
    this->pairState = PS_UNKNOWN;
    this->state = CS_UNKNOWN;
    this->gfeVersion = nullptr;
    this->appVersion = nullptr;
    this->maxLumaPixelsHEVC = 0;
    this->serverCodecModeSupport = 0;
    this->pendingQuit = false;
    this->gpuModel = nullptr;
    this->externalPort = this->remoteAddress.port();
    this->activeHttpsPort = 0;
}

void NvComputer::setRemoteAddress(QHostAddress address)
{
    QWriteLocker lock(&this->lock);

    Q_ASSERT(this->externalPort != 0);

    this->remoteAddress = NvAddress(address, this->externalPort);
}

void NvComputer::serialize(QSettings& settings, bool serializeApps) const
{
    QReadLocker lock(&this->lock);

    settings.setValue(SER_NAME, name);
    settings.setValue(SER_CUSTOMNAME, hasCustomName);
    settings.setValue(SER_UUID, uuid);
    settings.setValue(SER_MAC, macAddress);
    if (!wakeMacAddress.isEmpty()) {
        settings.setValue(SER_WAKEMAC, wakeMacAddress);
    }
    else {
        settings.remove(SER_WAKEMAC);
    }
    settings.setValue(SER_LOCALADDR, localAddress.address());
    settings.setValue(SER_LOCALPORT, localAddress.port());
    settings.setValue(SER_REMOTEADDR, remoteAddress.address());
    settings.setValue(SER_REMOTEPORT, remoteAddress.port());
    settings.setValue(SER_IPV6ADDR, ipv6Address.address());
    settings.setValue(SER_IPV6PORT, ipv6Address.port());
    settings.setValue(SER_MANUALADDR, manualAddress.address());
    settings.setValue(SER_MANUALPORT, manualAddress.port());
    settings.setValue(SER_TAILSCALEADDR, tailscaleAddress.address());
    settings.setValue(SER_TAILSCALEPORT, tailscaleAddress.port());
    settings.setValue(SER_SRVCERT, serverCert.toPem());
    settings.setValue(SER_NVIDIASOFTWARE, isNvidiaServerSoftware);
    settings.setValue(SER_ALIASSUFFIX, aliasSuffix);
    settings.setValue(SER_ADDRESSPINNED, isAddressPinned);
    settings.setValue(SER_STAGEIMAGE, stageImagePath);
    if (stageImageLightSet) {
        settings.setValue(SER_STAGEIMAGE_LIGHT, stageImagePathLight);
    }
    else {
        settings.remove(SER_STAGEIMAGE_LIGHT);
    }
    settings.remove(SER_STAGEPICOPACITY_OLD);
    settings.remove(SER_STAGESEED_OLD);
    settings.remove(SER_STAGEFROM_OLD);
    settings.remove(SER_STAGETO_OLD);
    if (homeDim >= 0) {
        settings.setValue(SER_HOMEDIM, homeDim);
    }
    settings.setValue(SER_LASTPLAYEDHOME, showLastPlayed);
    settings.setValue(SER_STENABLED, streamTweakEnabled);
    settings.setValue(SER_HELDASLEEP, heldAsleep);

    // Avoid deleting an existing applist if we couldn't get one
    if (!appList.isEmpty() && serializeApps) {
        settings.remove(SER_APPLIST);
        settings.beginWriteArray(SER_APPLIST);
        for (int i = 0; i < appList.count(); i++) {
            settings.setArrayIndex(i);
            appList.at(i).serialize(settings);
        }
        settings.endArray();
    }
}

bool NvComputer::isEqualSerialized(const NvComputer &that) const
{
    return this->name == that.name &&
           this->hasCustomName == that.hasCustomName &&
           this->uuid == that.uuid &&
           this->macAddress == that.macAddress &&
           this->wakeMacAddress == that.wakeMacAddress &&
           this->localAddress == that.localAddress &&
           this->remoteAddress == that.remoteAddress &&
           this->ipv6Address == that.ipv6Address &&
           this->manualAddress == that.manualAddress &&
           this->tailscaleAddress == that.tailscaleAddress &&
           this->serverCert == that.serverCert &&
           this->isNvidiaServerSoftware == that.isNvidiaServerSoftware &&
           this->aliasSuffix == that.aliasSuffix &&
           this->isAddressPinned == that.isAddressPinned &&
           this->stageImagePath == that.stageImagePath &&
           this->stageImagePathLight == that.stageImagePathLight &&
           this->stageImageLightSet == that.stageImageLightSet &&
           this->homeDim == that.homeDim &&
           this->showLastPlayed == that.showLastPlayed &&
           this->streamTweakEnabled == that.streamTweakEnabled &&
           this->heldAsleep == that.heldAsleep &&
           this->appList == that.appList;
}

void NvComputer::sortAppList()
{
    // A stable order for the host's own copy of the list (Home, the unlock flow). The host page
    // orders each section itself since 9.0.0 (AppModel::sortVisibleApps), so this no longer
    // has to agree with it: there are no pins in it any more.
    //
    // Read once for the whole sort rather than per comparison: the name comes off disk, and a
    // comparator is called O(n log n) times.
    const QString lastPlayed = PlaytimeManager::get()->lastPlayedOn(uuid).name;

    std::stable_sort(appList.begin(), appList.end(), [&lastPlayed](const NvApp& a, const NvApp& b) {
        int oa = appSortOrder(a.name, lastPlayed), ob = appSortOrder(b.name, lastPlayed);
        if (oa != ob) return oa < ob;
        return a.name.toLower() < b.name.toLower();
    });
}

NvComputer::NvComputer(NvHTTP& http, QString serverInfo)
{
    this->serverCert = http.serverCert();

    this->hasCustomName = false;
    this->name = NvHTTP::getXmlString(serverInfo, "hostname");
    if (this->name.isEmpty()) {
        this->name = "UNKNOWN";
    }

    this->uuid = NvHTTP::getXmlString(serverInfo, "uniqueid");

    // A freshly discovered host starts with the integration off: nothing has told us this
    // machine runs StreamTweak, and the Settings tab is where that gets decided. The
    // "upgrade from an older build" case is the QSettings constructor's, not this one.
    this->streamTweakEnabled = false;

    QString newMacString = NvHTTP::getXmlString(serverInfo, "mac");
    if (newMacString != "00:00:00:00:00:00") {
        QStringList macOctets = newMacString.split(':');
        for (const QString& macOctet : std::as_const(macOctets)) {
            this->macAddress.append((char) macOctet.toInt(nullptr, 16));
        }
    }

    QString codecSupport = NvHTTP::getXmlString(serverInfo, "ServerCodecModeSupport");
    if (!codecSupport.isEmpty()) {
        this->serverCodecModeSupport = codecSupport.toInt();
    }
    else {
        // Assume H.264 is always supported
        this->serverCodecModeSupport = SCM_H264;
    }

    bool validLink = false;
    const auto hostLink = NvHTTP::getXmlString(serverInfo, "PyroWaveHostLinkMbps").toUInt(&validLink);
    this->pyrowaveHostLinkMbps = validLink && hostLink <= 400000 ? hostLink : 0;
    // PyroWave Test (7.0.0): Vibeshine/Vibepollo 2.0.1 announce their paired UDP probe here.
    this->pyrowaveTestable = NvHTTP::getXmlString(serverInfo, "PyroWaveUdpProbeVersion") == "1" &&
                             NvHTTP::getXmlString(serverInfo, "PyroWaveUdpProbeBurstVersion") == "1";

    QString maxLumaPixelsHEVC = NvHTTP::getXmlString(serverInfo, "MaxLumaPixelsHEVC");
    if (!maxLumaPixelsHEVC.isEmpty()) {
        this->maxLumaPixelsHEVC = maxLumaPixelsHEVC.toInt();
    }
    else {
        this->maxLumaPixelsHEVC = 0;
    }

    this->displayModes = NvHTTP::getDisplayModeList(serverInfo);
    std::stable_sort(this->displayModes.begin(), this->displayModes.end(),
                     [](const NvDisplayMode& mode1, const NvDisplayMode& mode2) {
        return (uint64_t)mode1.width * mode1.height * mode1.refreshRate <
                (uint64_t)mode2.width * mode2.height * mode2.refreshRate;
    });

    // We can get an IPv4 loopback address if we're using the GS IPv6 Forwarder
    this->localAddress = NvAddress(NvHTTP::getXmlString(serverInfo, "LocalIP"), http.httpPort());
    // Reached over loopback — which happens whenever StreamLight runs on the machine that is
    // also the host — the server reports 127.0.0.1 as its LocalIP, the same way it reports
    // its Tailscale IP when reached over Tailscale. Was a `startsWith("127.")` string test,
    // which is blind to ::1.
    if (this->localAddress.isLoopback()) {
        this->localAddress = NvAddress();
    }

    // When the host is reached over Tailscale it reports its Tailscale-interface IP
    // as LocalIP. Letting that land in localAddress poisons route selection: the 100.x
    // endpoint answers from everywhere (including back on the LAN), so the poller would
    // pin to it and never fall back to the real LAN. Route it to the Tailscale slot
    // (kept as a last-resort fallback) instead and leave the LAN slot empty.
    if (this->localAddress.isTailscaleRange()) {
        this->tailscaleAddress = this->localAddress;
        this->localAddress = NvAddress();
    }

    QString httpsPort = NvHTTP::getXmlString(serverInfo, "HttpsPort");
    if (httpsPort.isEmpty() || (this->activeHttpsPort = httpsPort.toUShort()) == 0) {
        this->activeHttpsPort = DEFAULT_HTTPS_PORT;
    }

    // This is an extension which is not present in GFE. It is present for Sunshine to be able
    // to support dynamic HTTP WAN ports without requiring the user to manually enter the port.
    QString remotePortStr = NvHTTP::getXmlString(serverInfo, "ExternalPort");
    if (remotePortStr.isEmpty() || (this->externalPort = remotePortStr.toUShort()) == 0) {
        this->externalPort = http.httpPort();
    }

    QString remoteAddress = NvHTTP::getXmlString(serverInfo, "ExternalIP");
    if (!remoteAddress.isEmpty()) {
        this->remoteAddress = NvAddress(remoteAddress, this->externalPort);
    }
    else {
        this->remoteAddress = NvAddress();
    }

    // Defensively keep a Tailscale-range address out of the remote slot too (same
    // reasoning as LocalIP above), funnelling it into the Tailscale fallback.
    if (this->remoteAddress.isTailscaleRange()) {
        if (this->tailscaleAddress.isNull()) {
            this->tailscaleAddress = this->remoteAddress;
        }
        this->remoteAddress = NvAddress();
    }

    // Real Nvidia host software (GeForce Experience and RTX Experience) both use the 'Mjolnir'
    // codename in the state field and no version of Sunshine does. We can use this to bypass
    // some assumptions about Nvidia hardware that don't apply to Sunshine hosts.
    this->isNvidiaServerSoftware = NvHTTP::getXmlString(serverInfo, "state").contains("MJOLNIR");

    this->pairState = NvHTTP::getXmlString(serverInfo, "PairStatus") == "1" ?
                PS_PAIRED : PS_NOT_PAIRED;
    this->currentGameId = NvHTTP::getCurrentGame(serverInfo);
    this->appVersion = NvHTTP::getXmlString(serverInfo, "appversion");
    this->gfeVersion = NvHTTP::getXmlString(serverInfo, "GfeVersion");
    this->gpuModel = NvHTTP::getXmlString(serverInfo, "gputype");
    this->activeAddress = http.address();
    this->state = NvComputer::CS_ONLINE;
    this->pendingQuit = false;
}

bool NvComputer::wake() const
{
    // One payload per MAC: the one the host reports and, since 8.1.0, the one the user added
    // for another card of the same PC (wakeMacAddress, issue #45). Both are sent everywhere.
    QList<QByteArray> wolPayloads;

    {
        QReadLocker readLocker(&lock);

        if (state == NvComputer::CS_ONLINE) {
            qWarning() << name << "is already online";
            return true;
        }

        QList<QByteArray> macs;
        if (!macAddress.isEmpty()) {
            macs.append(macAddress);
        }
        if (!wakeMacAddress.isEmpty() && wakeMacAddress != macAddress) {
            macs.append(wakeMacAddress);
        }

        if (macs.isEmpty()) {
            qWarning() << name << "has no MAC address stored";
            return false;
        }

        // Create the WoL payloads
        for (const QByteArray& mac : std::as_const(macs)) {
            QByteArray wolPayload;
            wolPayload.append(QByteArray::fromHex("FFFFFFFFFFFF"));
            for (int i = 0; i < 16; i++) {
                wolPayload.append(mac);
            }
            Q_ASSERT(wolPayload.size() == 102);
            wolPayloads.append(wolPayload);
            qInfo().noquote() << "WoL for" << name << "to" << QString(mac.toHex(':'));
        }
    }

    // Ports used as-is
    const quint16 STATIC_WOL_PORTS[] = {
        9, // Standard WOL port (privileged port)
        47009, // Port opened by Moonlight Internet Hosting Tool for WoL (non-privileged port)
    };

    // Ports offset by the HTTP base port for hosts using alternate ports
    const quint16 DYNAMIC_WOL_PORTS[] = {
        47998, 47999, 48000, 48002, 48010, // Ports opened by GFE
    };

    // Add the addresses that we know this host to be
    // and broadcast addresses for this link just in
    // case the host has timed out in ARP entries.
    QMap<QString, quint16> addressMap;
    QSet<quint16> basePortSet;
    const auto uniqueHostAddresses = uniqueAddresses();
    for (const NvAddress& addr : uniqueHostAddresses) {
        addressMap.insert(addr.address(), addr.port());
        basePortSet.insert(addr.port());
    }
    addressMap.insert("255.255.255.255", 0);

    // Try to broadcast on all available NICs
    const auto allInterfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& nic : allInterfaces) {
        // Ensure the interface is up and skip the loopback adapter
        if ((nic.flags() & QNetworkInterface::IsUp) == 0 ||
                (nic.flags() & QNetworkInterface::IsLoopBack) != 0) {
            continue;
        }

        QHostAddress allNodesMulticast("FF02::1");
        const auto allInterfaceAddresses = nic.addressEntries();
        for (const QNetworkAddressEntry& addr : allInterfaceAddresses) {
            // Store the scope ID for this NIC if IPv6 is enabled
            if (!addr.ip().scopeId().isEmpty()) {
                allNodesMulticast.setScopeId(addr.ip().scopeId());
            }

            // Skip IPv6 which doesn't support broadcast
            if (!addr.broadcast().isNull()) {
                addressMap.insert(addr.broadcast().toString(), 0);
            }
        }

        if (!allNodesMulticast.scopeId().isEmpty()) {
            addressMap.insert(allNodesMulticast.toString(), 0);
        }
    }

    // Try all unique address strings or host names
    bool success = false;
    for (auto i = addressMap.constBegin(); i != addressMap.constEnd(); i++) {
        QHostAddress literalAddress;
        QList<QHostAddress> addressList;

        // If this is an IPv4/IPv6 literal, don't use QHostInfo::fromName() because that will
        // try to perform a reverse DNS lookup that leads to delays sending WoL packets.
        if (literalAddress.setAddress(i.key())) {
            addressList.append(literalAddress);
        }
        else {
            QHostInfo hostInfo = QHostInfo::fromName(i.key());
            if (hostInfo.error() != QHostInfo::NoError) {
                qWarning() << "Error resolving" << i.key() << ":" << hostInfo.errorString();
                continue;
            }

            addressList.append(hostInfo.addresses());
        }

        // Try all IP addresses that this string resolves to
        for (QHostAddress& address : addressList) {
            QUdpSocket sock;

            // Send to all static ports
            for (quint16 port : STATIC_WOL_PORTS) {
                for (const QByteArray& wolPayload : std::as_const(wolPayloads)) {
                    if (sock.writeDatagram(wolPayload, address, port)) {
                        qInfo().nospace().noquote() << "Sent WoL packet to " << name << " via " << address.toString() << ":" << port;
                        success = true;
                    }
                    else {
                        qWarning() << "Send failed:" << sock.error();
                    }
                }
            }

            QList<quint16> basePorts;
            if (i.value() != 0) {
                // If we have a known base port for this address, use only that port
                basePorts.append(i.value());
            }
            else {
                // If this is a broadcast address without a known HTTP port, try all of them
                basePorts.append(basePortSet.values());
            }

            // Send to all dynamic ports using the HTTP port offset(s) for this address
            for (quint16 basePort : basePorts) {
                for (quint16 port : DYNAMIC_WOL_PORTS) {
                    port = (port - 47989) + basePort;

                    for (const QByteArray& wolPayload : std::as_const(wolPayloads)) {
                        if (sock.writeDatagram(wolPayload, address, port)) {
                            qInfo().nospace().noquote() << "Sent WoL packet to " << name << " via " << address.toString() << ":" << port;
                            success = true;
                        }
                        else {
                            qWarning() << "Send failed:" << sock.error();
                        }
                    }
                }
            }
        }
    }

    return success;
}

NvComputer::ReachabilityType NvComputer::getActiveAddressReachability() const
{
    NvAddress copyOfActiveAddress;

    {
        QReadLocker readLocker(&lock);

        if (activeAddress.isNull()) {
            return ReachabilityType::RI_UNKNOWN;
        }

        // Grab a copy of the active address to avoid having to hold
        // the computer lock while doing socket operations
        copyOfActiveAddress = activeAddress;
    }

    QTcpSocket s;
    s.setProxy(QNetworkProxy::NoProxy);
    s.connectToHost(copyOfActiveAddress.address(), copyOfActiveAddress.port());
    if (s.waitForConnected(3000)) {
        Q_ASSERT(!s.localAddress().isNull());
        Q_ASSERT(!s.peerAddress().isNull());

        const auto allInterfaces = QNetworkInterface::allInterfaces();
        for (const QNetworkInterface& nic : allInterfaces) {
            // Ensure the interface is up
            if ((nic.flags() & QNetworkInterface::IsUp) == 0) {
                continue;
            }

            const auto allInterfaceAddresses = nic.addressEntries();
            for (const QNetworkAddressEntry& addr : allInterfaceAddresses) {
                if (addr.ip() == s.localAddress()) {
                    qInfo() << "Found matching interface:" << nic.humanReadableName() << nic.hardwareAddress() << nic.flags();

#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
                    qInfo() << "Interface Type:" << nic.type();
                    qInfo() << "Interface MTU:" << nic.maximumTransmissionUnit();

                    if (nic.type() == QNetworkInterface::Virtual ||
                            nic.type() == QNetworkInterface::Ppp) {
                        // Treat PPP and virtual interfaces as likely VPNs
                        return ReachabilityType::RI_VPN;
                    }

                    if (nic.maximumTransmissionUnit() != 0 && nic.maximumTransmissionUnit() < 1500) {
                        // Treat MTUs under 1500 as likely VPNs
                        return ReachabilityType::RI_VPN;
                    }
#endif

                    if (nic.flags() & QNetworkInterface::IsPointToPoint) {
                        // Treat point-to-point links as likely VPNs.
                        // This check detects OpenVPN on Unix-like OSes.
                        return ReachabilityType::RI_VPN;
                    }

#ifdef Q_OS_WINDOWS
                    if (nic.name().startsWith("iftype53_") || nic.name().startsWith("iftype131_")) {
                        // Match by NDIS interface type. These values are Microsoft's recommended values for VPN connections:
                        // https://learn.microsoft.com/en-US/troubleshoot/windows-client/networking/windows-connection-manager-disconnects-wlan#more-information
                        //
                        // The following VPNs use IF_TYPE_PROP_VIRTUAL under Windows:
                        //  - WireguardNT VPNs
                        //  - All WinTun-based VPNs (such as Slack Nebula)
                        //  - OpenVPN with tap-windows6
                        return ReachabilityType::RI_VPN;
                    }
#endif

                    if (nic.hardwareAddress().startsWith("00:FF", Qt::CaseInsensitive)) {
                        // OpenVPN TAP interfaces have a MAC address starting with 00:FF on Windows
                        return ReachabilityType::RI_VPN;
                    }

                    if (nic.humanReadableName().startsWith("ZeroTier")) {
                        // ZeroTier interfaces always start with "ZeroTier"
                        return ReachabilityType::RI_VPN;
                    }

                    if (nic.humanReadableName().contains("VPN")) {
                        // This one is just a final VPN heuristic if all else fails
                        return ReachabilityType::RI_VPN;
                    }

                    // Didn't meet any of our VPN heuristics. Let's see if the peer address is on-link.
                    Q_ASSERT(addr.prefixLength() >= 0);
                    if (addr.prefixLength() >= 0 && s.localAddress().isInSubnet(s.peerAddress(), addr.prefixLength())) {
                        return ReachabilityType::RI_LAN;
                    }

                    // Default to unknown if nothing else matched
                    return ReachabilityType::RI_UNKNOWN;
                }
            }
        }

        qWarning() << "No match found for address:" << s.localAddress();
        return ReachabilityType::RI_UNKNOWN;
    }
    else {
        // If we fail to connect, just pretend that it's not a VPN
        qWarning() << "Unable to check for reachability within 3 seconds";
        return ReachabilityType::RI_UNKNOWN;
    }
}

bool NvComputer::updateAppList(QVector<NvApp> newAppList) {
    if (appList == newAppList) {
        return false;
    }

    // Propagate client-side attributes to the new app list
    for (const NvApp& existingApp : std::as_const(appList)) {
        for (NvApp& newApp : newAppList) {
            if (existingApp.id == newApp.id) {
                newApp.hidden = existingApp.hidden;
                newApp.directLaunch = existingApp.directLaunch;
            }
        }
    }

    appList = newAppList;
    sortAppList();
    return true;
}

QString NvComputer::storageKey() const
{
    QReadLocker readLocker(&lock);
    return aliasSuffix.isEmpty() ? uuid : (uuid + QStringLiteral("#") + aliasSuffix);
}

QVector<NvAddress> NvComputer::uniqueAddresses() const
{
    QReadLocker readLocker(&lock);
    QVector<NvAddress> uniqueAddressList;

    // Pinned hosts (e.g. Tailscale clones) reach the PC only through their
    // manualAddress. Skipping the other endpoints prevents the poller from
    // ever falling back to a LAN/remote address that belongs to the parent
    // tile, which would silently merge the two.
    if (isAddressPinned && !manualAddress.isNull()) {
        uniqueAddressList.append(manualAddress);
        Q_ASSERT(!uniqueAddressList.isEmpty());
        return uniqueAddressList;
    }

    // When the host's "Tailscale" option is chosen, force the 100.x endpoint to the
    // front so the poller pins the active connection to Tailscale even on the LAN.
    if (preferTailscaleAddress && !tailscaleAddress.isNull()) {
        uniqueAddressList.append(tailscaleAddress);
    }

    // Start with addresses correctly ordered
    uniqueAddressList.append(activeAddress);
    uniqueAddressList.append(localAddress);
    uniqueAddressList.append(remoteAddress);
    uniqueAddressList.append(ipv6Address);
    uniqueAddressList.append(manualAddress);
    // Tailscale endpoint as a fallback: when the LAN/remote paths are unreachable
    // (remote connection) the active address naturally becomes Tailscale.
    uniqueAddressList.append(tailscaleAddress);

    // Prune duplicates (always giving precedence to the first)
    for (int i = 0; i < uniqueAddressList.count(); i++) {
        if (uniqueAddressList[i].isNull()) {
            uniqueAddressList.remove(i);
            i--;
            continue;
        }
        for (int j = i + 1; j < uniqueAddressList.count(); j++) {
            if (uniqueAddressList[i] == uniqueAddressList[j]) {
                // Always remove the later occurrence
                uniqueAddressList.remove(j);
                j--;
            }
        }
    }

    // We must have at least 1 address
    Q_ASSERT(!uniqueAddressList.isEmpty());

    return uniqueAddressList;
}

bool NvComputer::update(const NvComputer& that)
{
    bool changed = false;

    // Lock us for write and them for read
    QWriteLocker thisLock(&this->lock);
    QReadLocker thatLock(&that.lock);

    // UUID may not change or we're talking to a new PC
    Q_ASSERT(this->uuid == that.uuid);

#define ASSIGN_IF_CHANGED(field)       \
    if (this->field != that.field) {   \
        this->field = that.field;      \
        changed = true;                \
    }

#define ASSIGN_IF_CHANGED_AND_NONEMPTY(field) \
    if (!that.field.isEmpty() &&              \
        this->field != that.field) {          \
        this->field = that.field;             \
        changed = true;                       \
    }

#define ASSIGN_IF_CHANGED_AND_NONNULL(field)  \
    if (!that.field.isNull() &&               \
        this->field != that.field) {          \
        this->field = that.field;             \
        changed = true;                       \
    }

    if (!hasCustomName) {
        // Only overwrite the name if it's not custom
        ASSIGN_IF_CHANGED(name);
    }
    ASSIGN_IF_CHANGED_AND_NONEMPTY(macAddress);
    // Don't let a Tailscale-routed poll overwrite the LAN endpoints: when reached
    // over Tailscale the host reports its Tailscale-interface IP as LocalIP, which
    // would collapse localAddress onto the 100.x address (both IP lines identical,
    // and the active connection stuck on Tailscale even back on the LAN). Keep the
    // LAN-discovered values in that case. (Same idea as the old isAddressPinned clone.)
    bool viaTailscale = !this->tailscaleAddress.isNull()
                        && that.activeAddress == this->tailscaleAddress;
    if (!this->isAddressPinned && !viaTailscale) {
        ASSIGN_IF_CHANGED_AND_NONNULL(localAddress);
        ASSIGN_IF_CHANGED_AND_NONNULL(remoteAddress);
        ASSIGN_IF_CHANGED_AND_NONNULL(ipv6Address);
    }
    // Adopt a Tailscale endpoint discovered from the host's reported addresses
    // (classified in the serverinfo constructor), but never clobber one already
    // provided by the StreamTweak bridge — that one is authoritative.
    if (this->tailscaleAddress.isNull() && !that.tailscaleAddress.isNull()) {
        this->tailscaleAddress = that.tailscaleAddress;
        changed = true;
    }
    ASSIGN_IF_CHANGED_AND_NONNULL(manualAddress);
    ASSIGN_IF_CHANGED(activeHttpsPort);
    ASSIGN_IF_CHANGED(externalPort);
    ASSIGN_IF_CHANGED(pairState);
    ASSIGN_IF_CHANGED(serverCodecModeSupport);
    ASSIGN_IF_CHANGED(pyrowaveHostLinkMbps);
    ASSIGN_IF_CHANGED(pyrowaveTestable);
    ASSIGN_IF_CHANGED(currentGameId);
    ASSIGN_IF_CHANGED(activeAddress);
    ASSIGN_IF_CHANGED(state);
    ASSIGN_IF_CHANGED(gfeVersion);
    ASSIGN_IF_CHANGED(appVersion);
    ASSIGN_IF_CHANGED(isNvidiaServerSoftware);
    ASSIGN_IF_CHANGED(maxLumaPixelsHEVC);
    ASSIGN_IF_CHANGED(gpuModel);
    ASSIGN_IF_CHANGED_AND_NONNULL(serverCert);
    ASSIGN_IF_CHANGED_AND_NONEMPTY(displayModes);

    if (!that.appList.isEmpty()) {
        // updateAppList() handles merging client-side attributes
        updateAppList(that.appList);
    }

    return changed;
}
