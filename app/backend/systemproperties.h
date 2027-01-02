#pragma once

#include <QObject>
#include <QRect>
#include <QVariantMap>

#include "SDL_compat.h"

class SystemProperties : public QObject
{
    Q_OBJECT

    friend class SystemPropertyQueryThread;

public:
    SystemProperties();
    ~SystemProperties();

    // Static properties queried synchronously during the constructor
    Q_PROPERTY(bool isRunningWayland MEMBER isRunningWayland CONSTANT)
    Q_PROPERTY(bool isRunningXWayland MEMBER isRunningXWayland CONSTANT)
    Q_PROPERTY(bool isWow64 MEMBER isWow64 CONSTANT)
    Q_PROPERTY(QString friendlyNativeArchName MEMBER friendlyNativeArchName CONSTANT)
    Q_PROPERTY(bool hasDesktopEnvironment MEMBER hasDesktopEnvironment CONSTANT)
    Q_PROPERTY(bool hasBrowser MEMBER hasBrowser CONSTANT)
    Q_PROPERTY(bool hasDiscordIntegration MEMBER hasDiscordIntegration CONSTANT)
    Q_PROPERTY(bool hasPyroWave MEMBER hasPyroWave CONSTANT)
    Q_PROPERTY(bool usesMaterial3Theme MEMBER usesMaterial3Theme CONSTANT)
    Q_PROPERTY(QString versionString MEMBER versionString CONSTANT)

    // True on the first launch after upgrading from a build that shared Moonlight's
    // settings store (5.3.0 and earlier), where nothing carries over. Drives the
    // one-time notice on the host list — see storereset.h. CONSTANT because the
    // answer is decided once at startup, before any of this exists.
    Q_PROPERTY(bool settingsWereReset MEMBER settingsWereReset CONSTANT)

    /*
     * True when this machine is configured for the Xbox full screen experience — a handheld
     * device form, or a gaming home app set. Windows-only; false everywhere else.
     *
     * It gates rebuilding the native window on the way out of a stream (main.qml), which is
     * the only known cure for the grey screen that shell leaves behind and a pointless step
     * anywhere else.
     *
     * ⚠️ It says DEVICE, not SESSION, and that is not a shortcut — it is what the data
     * allows. Measured on 01/09/2026, an Ally in the Xbox experience and an ordinary desktop
     * are indistinguishable from inside the process: explorer.exe is the shell in both,
     * GetShellWindow, the taskbar, Progman and Winlogon all read the same. The only thing
     * that moved with the shell was Progman's visibility, and only when the device had
     * BOOTED into the experience — not when it was entered from the desktop, which is the
     * case where the grey screen was actually observed. So a session detector would have
     * skipped the fix exactly where it is needed.
     *
     * The consequence, stated rather than hidden: on a handheld the rebuild runs even in
     * desktop mode. That errs towards the working behaviour and away from the hitch, which
     * is the right way round for a defect that reads as a broken app.
     */
    Q_PROPERTY(bool isGamingPostureDevice MEMBER isGamingPostureDevice CONSTANT)

    // Properties queried asynchronously (startAsyncLoad() must be called!)
    Q_PROPERTY(bool hasHardwareAcceleration MEMBER hasHardwareAcceleration NOTIFY hasHardwareAccelerationChanged)
    Q_PROPERTY(bool rendererAlwaysFullScreen MEMBER rendererAlwaysFullScreen NOTIFY rendererAlwaysFullScreenChanged)
    Q_PROPERTY(QString unmappedGamepads MEMBER unmappedGamepads NOTIFY unmappedGamepadsChanged)
    Q_PROPERTY(QSize maximumResolution MEMBER maximumResolution NOTIFY maximumResolutionChanged)
    Q_PROPERTY(bool supportsHdr MEMBER supportsHdr NOTIFY supportsHdrChanged)

    // Either startAsyncLoad()+waitForAsyncLoad() or refreshDisplays() must be invoked first
    Q_INVOKABLE QRect getNativeResolution(int displayIndex);
    Q_INVOKABLE QRect getSafeAreaResolution(int displayIndex);
    Q_INVOKABLE int getRefreshRate(int displayIndex);

    /*
     * What the resolution and frame-rate pickers offer (5.5.0): the presets plus whatever
     * this machine's displays report, already deduplicated, sorted and labelled.
     *
     *   { fps: [{value, label, isNative}], res: [{width, height, label, isNative}],
     *     fpsHint: "165 Hz", resHint: "2560x1600", displays: 1 }
     *
     * Read once when a picker is built. The answer cannot change while it is on screen —
     * refreshDisplays() runs at startup and nothing calls it again.
     */
    Q_INVOKABLE QVariantMap videoOptions();

    /**
     * The VRR stream rate recommended for the client display, and the refresh it was
     * derived from: { fps, refreshHz }, or an empty map when no display reports a
     * usable rate. Settings shows it as a subline under Frame rate when VRR is on.
     *
     * ⚠️ Advisory only. It never rewrites the saved frame rate, and the FPS strip is
     * still built from VideoOptions — §73.4.1 decided against a second, VRR-flavoured
     * list that reorders itself when a switch is flipped. The arithmetic is
     * VrrRatePolicy's, so this and the pacing gate cannot drift apart.
     */
    Q_INVOKABLE QVariantMap vrrRecommendation();

    /**
     * The changelog of the major release this build belongs to (7.0.0): every entry from X.0.0
     * up to the running version, newest first, parsed from the changelog.txt embedded in the
     * resources. Each entry is { version, name, date, intro, sections: [{ title, items:
     * [{ lead, text }] }] } — a bullet's lead is the part before its em dash. About shows it.
     */
    Q_INVOKABLE QVariantList changelogForCurrentMajor() const;

    Q_INVOKABLE void startAsyncLoad();
    Q_INVOKABLE void waitForAsyncLoad();
    Q_INVOKABLE void refreshDisplays();

    // Restarts StreamLight by spawning a detached copy of the running executable
    // (with the same CLI arguments) and quitting the current process. Used by
    // settings that require a fresh boot to take effect (e.g. Tailscale auto-start).
    Q_INVOKABLE void restartApplication();

    // Powers off THIS (client) PC. Used by the Power dialog's "Client" / "Both"
    // targets. Windows-only; a no-op on other platforms.
    // ⚠️ No "install updates" since 8.8.4: SHUTDOWN_INSTALL_UPDATES never installed the updates
    // updatesPending() reports (installed, waiting for a restart) — §120. Restart finishes them.
    Q_INVOKABLE void shutdownClient();

    /*
     * THIS device's power modes (6.2.0), read from the running system — never from what the
     * Ally or any particular client is known to have. Same rules as StreamTweak's
     * HostPowerCapabilities, so both rows of the Power dialog mean the same thing:
     *   "sleep"     — S1-S3, or Modern Standby (entered by turning the display off)
     *   "restart", "shutdown" — whenever the user holds SeShutdownPrivilege
     * No "hibernate", though StreamTweak offers it for the host: see clientPowerModes().
     * An empty list means the account may not power the machine down at all.
     */
    Q_INVOKABLE QStringList clientPowerModes();

    // Carries out one of clientPowerModes(). installUpdates applies to restart only (8.8.4).
    Q_INVOKABLE void powerClient(const QString& mode, bool installUpdates = false);

    // This machine's name, as the Power dialog labels the "This device" row.
    Q_INVOKABLE QString clientName();

    // The microphones of this device (9.5.0, issue #68), for StreamTweak > Setup: {id, name}.
    Q_INVOKABLE QVariantList microphones() const;

    // True when this (client) PC has a Windows update installed and waiting for a
    // reboot. Read-only registry probe; Windows-only (false elsewhere). Used to hint
    // the user in the Power dialog. Like the host side, a false result does not
    // guarantee there is nothing to install — see WindowsUpdateState on the host.
    Q_INVOKABLE bool updatesPending();

    // This device's wired connection, for Settings — which has no host in context.
    // Returns {usable, mbps, adapter, reason, status}. Host-specific screens must use
    // ComputerModel::probeLocalLink() instead: a given host can still be reached over
    // Wi-Fi or Tailscale while the default route is a perfectly good cable.
    Q_INVOKABLE QVariantMap localLinkInfo();

    // Destroys and rebuilds the native window behind our top-level QWindow, preserving
    // geometry and visibility. Used on return from a stream under the Xbox full screen
    // experience, where Qt keeps presenting frames at full rate (frameSwapped climbs,
    // isExposed() is true, the window is foreground and not cloaked) yet nothing reaches
    // the display — the window's composition binding did not survive the stream window
    // taking exclusive full screen. Showing, raising and re-entering full screen all leave
    // the same HWND in place and change nothing; only a new HWND gets a new swap chain and
    // a fresh binding. Windows-only in effect, harmless elsewhere.
    Q_INVOKABLE void recreateNativeWindow();

    // The user has read the "settings were reset" notice. Stamps the store marker so
    // it never appears again. Not tied to settingsWereReset staying true for the rest
    // of this session: the property is CONSTANT and the dialog is shown once anyway.
    Q_INVOKABLE void acknowledgeSettingsReset();

signals:
    void unmappedGamepadsChanged();
    void hasHardwareAccelerationChanged();
    void rendererAlwaysFullScreenChanged();
    void maximumResolutionChanged();
    void supportsHdrChanged();

private slots:
    void updateDecoderProperties(bool hasHardwareAcceleration, bool rendererAlwaysFullScreen, QSize maximumResolution, bool supportsHdr);

private:
    QThread* systemPropertyQueryThread = nullptr;
    SDL_Window* testWindow = nullptr;

    // Properties set by the constructor
    bool isRunningWayland;
    bool isRunningXWayland;
    bool isWow64;
    QString friendlyNativeArchName;
    bool hasDesktopEnvironment;
    bool hasBrowser;
    bool hasDiscordIntegration;
    bool hasPyroWave;
    QString versionString;
    bool usesMaterial3Theme;
    bool settingsWereReset;
    bool isGamingPostureDevice;

    // Properties only set if startAsyncLoad() is called
    bool hasHardwareAcceleration;
    bool rendererAlwaysFullScreen;
    QSize maximumResolution;
    bool supportsHdr;
    QString unmappedGamepads;

    // Properties set by refreshDisplays()
    QList<QRect> monitorNativeResolutions;
    QList<QRect> monitorSafeAreaResolutions;
    QList<int> monitorRefreshRates;
};

