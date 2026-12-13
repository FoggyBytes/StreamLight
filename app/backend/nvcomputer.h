#pragma once

#include "nvhttp.h"
#include "nvaddress.h"

#include <QThread>
#include <QReadWriteLock>
#include <QSettings>
#include <QRunnable>

class CopySafeReadWriteLock : public QReadWriteLock
{
public:
    CopySafeReadWriteLock() = default;

    // Don't actually copy the QReadWriteLock
    CopySafeReadWriteLock(const CopySafeReadWriteLock&) : QReadWriteLock() {}
    CopySafeReadWriteLock& operator=(const CopySafeReadWriteLock &) { return *this; }
};

class NvComputer
{
    friend class PcMonitorThread;
    friend class ComputerManager;
    friend class PendingQuitTask;

private:
    void sortAppList();

    bool updateAppList(QVector<NvApp> newAppList);

    bool pendingQuit;

public:
    NvComputer() = default;

    // Caller is responsible for synchronizing read access to the other host
    NvComputer(const NvComputer&) = default;

    // Caller is responsible for synchronizing read access to the other host
    NvComputer& operator=(const NvComputer &) = default;

    explicit NvComputer(NvHTTP& http, QString serverInfo);

    explicit NvComputer(QSettings& settings);

    void
    setRemoteAddress(QHostAddress);

    bool
    update(const NvComputer& that);

    bool
    wake() const;

    enum ReachabilityType
    {
        RI_UNKNOWN,
        RI_LAN,
        RI_VPN,
    };

    ReachabilityType
    getActiveAddressReachability() const;

    QVector<NvAddress>
    uniqueAddresses() const;

    /**
     * Storage key used by ComputerManager::m_KnownHosts.
     *
     * Always returns the real uuid for normal hosts (aliasSuffix empty).
     * For locally-cloned hosts (e.g. Tailscale dual-tile), returns
     * "<uuid>#<aliasSuffix>" so multiple tiles for the same physical PC
     * (same Moonlight uuid) can coexist in the map. The uuid field itself
     * is never modified — Moonlight protocol identity stays intact.
     */
    QString
    storageKey() const;

    void
    serialize(QSettings& settings, bool serializeApps) const;

    // Caller is responsible for synchronizing read access to both hosts
    bool
    isEqualSerialized(const NvComputer& that) const;

    enum PairState
    {
        PS_UNKNOWN,
        PS_PAIRED,
        PS_NOT_PAIRED
    };

    enum ComputerState
    {
        CS_UNKNOWN,
        CS_ONLINE,
        CS_OFFLINE
    };

    // Ephemeral traits
    ComputerState state;
    PairState pairState;
    NvAddress activeAddress;
    uint16_t activeHttpsPort;
    int currentGameId;
    QString gfeVersion;
    QString appVersion;
    QVector<NvDisplayMode> displayModes;
    int maxLumaPixelsHEVC;
    int serverCodecModeSupport;
    // Optional paired-host /serverinfo extension; zero means unknown.
    uint32_t pyrowaveHostLinkMbps = 0;
    // The host offers the PyroWave Test's UDP probe (7.0.0; Vibeshine/Vibepollo 2.0.1+).
    bool pyrowaveTestable = false;
    QString gpuModel;
    // Transient: when true, uniqueAddresses() returns tailscaleAddress first so the
    // poller pins the active connection to Tailscale even on the LAN (used by the
    // host's "Tailscale" option to force the 100.x path). Never persisted.
    bool preferTailscaleAddress = false;

    // Persisted traits
    NvAddress localAddress;
    NvAddress remoteAddress;
    NvAddress ipv6Address;
    NvAddress manualAddress;
    // The host's Tailscale (100.x) endpoint, learned from StreamTweak's TAILSCALE
    // bridge command and stored on the host itself (no separate clone tile). Probed
    // by the poller as a fallback, so the active address becomes Tailscale when the
    // LAN path is unreachable (remote). Persisted; not overwritten by update().
    NvAddress tailscaleAddress;
    QByteArray macAddress;
    // A second network card that can wake this PC (8.1.0, issue #45), typed by the user.
    // macAddress is the card /serverinfo answers on — the one the host streams on — and it
    // is rewritten on every poll, so a MAC the user chose lives here instead. The magic packet
    // goes to both: a wrong one costs nothing and cannot break a wake that already worked.
    // Empty = none. Persisted; not overwritten by update().
    QByteArray wakeMacAddress;
    QString name;
    bool hasCustomName;
    QString uuid;
    QSslCertificate serverCert;
    QVector<NvApp> appList;
    bool isNvidiaServerSoftware;
    // Local-only tag that disambiguates multiple tiles for the same uuid.
    // Empty for the primary tile. "tailscale" for the Tailscale clone.
    QString aliasSuffix;
    // When true, NvComputer::update() will not overwrite local/remote/ipv6
    // addresses (used by Tailscale clones so the poller cannot collapse them
    // back onto the parent's LAN endpoint). Persisted to QSettings.
    bool isAddressPinned = false;
    // The stage backdrop for this host, in the order it is resolved: a picture the user
    // picked, else a colour they picked, else nothing (and the Home screen falls back to a
    // hash of the host name). The derived pair is stored alongside the source so the
    // gradient does not have to be re-extracted from a JPEG on every launch — and so it
    // survives the picture being moved or deleted.
    //
    // It lives on the host and not on a profile deliberately: "docked" and "handheld" are
    // two ways of using the SAME host and must look the same. Same reasoning, and the same
    // storage, as tailscaleAddress above.
    // 7.0.0: a picture only. The colour a host used to have (a hue from the name, a picked
    // swatch, a pair derived from the picture) was dropped: the card is the theme's surface.
    QString stageImagePath;
    // The picture for the Light theme (13/10/2026): each theme keeps its own. Until one is chosen
    // in Light (stageImageLightSet false) Light shows the Dark one, so an update changes nothing;
    // once set — even to nothing, by Clear — it is Light's own.
    QString stageImagePathLight;
    bool stageImageLightSet = false;
    // How much this host's picture is darkened on Home, in percent (9.0.0, plan phase 1 — it
    // replaces the card's opacity of 6.0.0-8.8.x, there being no card any more). -1 means never
    // set and reads as the default, which is how every host saved before 9.0.0 arrives. The
    // range and the default live in ComputerModel (HomeDimMax / HomeDimDefault), not here.
    int homeDim = -1;
    // Whether Home shows the last game played on this host — its logo or name, "Last played …"
    // and Play again — and offers its wallpaper as a background (9.2.0, issue #60; Options →
    // Background). Off: the tile shows the host's background and the dock only, and a stored
    // "@game" background reads as the colour. A game streaming right now is shown either way.
    bool showLastPlayed = true;

    // Whether StreamLight may use the StreamTweak integration on this host: link matching,
    // remote power and Windows Update, the PIN unlock, the last-session panel, store
    // badges, host metrics, the launch curtain, session telemetry. Streaming is never
    // affected either way.
    //
    // Per host and not global, because the answer differs per host: one global switch
    // could not tell a StreamTweak host from a plain Sunshine box, so ON would leave the
    // wake waiting on the wrong one and OFF would kill the features on the right one.
    // Same reasoning and the same storage as the stage* fields above.
    //
    // Off for a newly discovered host. A host stored by an older build has no key at all,
    // and that case is NOT the same as off — see the seed in the QSettings constructor.
    bool streamTweakEnabled;

    // This client put the host to sleep or into hibernation (6.2.0) and has not woken it
    // since. While it is set NOTHING in StreamLight opens a connection to the host: no
    // serverinfo polling, no bridge request, no follow-up of an mDNS answer. A sleeping NIC
    // with "wake on pattern match" on wakes for an incoming TCP SYN, so the first poll after
    // this device itself woke up used to wake the host with it (measured 19/09/2026, §77).
    // Cleared only by Wake. Persisted, so a restart of StreamLight does not wake it either.
    bool heldAsleep = false;
    // Remember to update isEqualSerialized() when adding fields here!

    // Set when the QSettings constructor had to repair persisted addresses. Deliberately
    // NOT serialized and NOT part of isEqualSerialized(): it is not a trait of the host, it
    // is a message to the loader saying "the copy on disk is stale, write this one out".
    bool migratedOnLoad = false;

    // Synchronization
    mutable CopySafeReadWriteLock lock;

private:
    uint16_t externalPort;
};
