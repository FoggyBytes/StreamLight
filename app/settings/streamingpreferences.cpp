#include "streamingpreferences.h"
#include "streaming/video/pyrowave/pyrowavebitrate.h"
#include "utils.h"

#include <QSettings>
#include <QReadWriteLock>
#include <QtMath>

#include <QtDebug>

#define SER_STREAMSETTINGS "streamsettings"
#define SER_WIDTH "width"
#define SER_HEIGHT "height"
#define SER_FPS "fps"
#define SER_BITRATE "bitrate"
// "unlockbitrate" (Unlock bitrate limit) was removed in 6.4.0: the ceiling is always the unlocked
// one now. The key stays in old registries, unread.
#define SER_AUTOADJUSTBITRATE "autoadjustbitrate"
#define SER_FULLSCREEN "fullscreen"
#define SER_VSYNC "vsync"
#define SER_FRACTIONALVSYNC "fractionalvsync"
#define SER_ENABLEVRR "enablevrr"
#define SER_FPSBEFOREVRR "fpsbeforevrr"
#define SER_VRRLATENCYMODE "vrrlatencymode"
#define SER_SMOOTHVRRFRAMETIMING "smoothvrrframetiming"
#define SER_GAMEOPTS "gameopts"
#define SER_HOSTAUDIO "hostaudio"
#define SER_MULTICONT "multicontroller"
#define SER_AUDIOCFG "audiocfg"
#define SER_VIDEOCFG "videocfg"
#define SER_HDR "hdr"
#define SER_YUV444 "yuv444"
#define SER_VIDEODEC "videodec"
#define SER_WINDOWMODE "windowmode"
#define SER_MDNS "mdns"
#define SER_QUITAPPAFTER "quitAppAfter"
#define SER_ABSMOUSEMODE "mouseacceleration"
#define SER_ABSTOUCHMODE "abstouchmode"
#define SER_STARTWINDOWED "startwindowed"
#define SER_FRAMEPACING "framepacing"
#define SER_FRAMEPACINGMODE "framepacingmode"
#define SER_CONNWARNINGS "connwarnings"
#define SER_CONFWARNINGS "confwarnings"
#define SER_UIDISPLAYMODE "uidisplaymode"
#define SER_RICHPRESENCE "richpresence"
#define SER_GAMEPADMOUSE "gamepadmouse"
#define SER_DEFAULTVER "defaultver"
#define SER_PACKETSIZE "packetsize"
#define SER_DETECTNETBLOCKING "detectnetblocking"
#define SER_AUTORECONNECTNOVIDEO "autoreconnectnovideo"
#define SER_MATCHHOSTLINKSPEED "matchhostlinkspeed"
#define SER_WAITFORGAME "waitforgame"
#define SER_CLIPBOARDSYNC "clipboardsync"
#define SER_SHAREMICROPHONE "sharemicrophone"
#define SER_MICROPHONE "microphone"
#define SER_SHOWPERFOVERLAY "showperfoverlay"
#define SER_OVERLAYMODE "overlaymode"
#define SER_OVERLAYPOSITION "overlayposition"
#define SER_OVERLAYLAYOUT "overlaylayout"
#define SER_OVERLAYFONTSIZE "overlayfontsize"
#define SER_OVERLAYTRANSPARENCY "overlaytransparency"
#define SER_OVERLAYITEMS "overlayitems"
#define SER_OVERLAYBARITEMS "overlaybaritems"
#define SER_SWAPMOUSEBUTTONS "swapmousebuttons"
#define SER_MUTEONFOCUSLOSS "muteonfocusloss"
#define SER_BACKGROUNDGAMEPAD "backgroundgamepad"
#define SER_REVERSESCROLL "reversescroll"
#define SER_SWAPFACEBUTTONS "swapfacebuttons"
#define SER_CAPTURESYSKEYS "capturesyskeys"
#define SER_KEEPAWAKE "keepawake"
#define SER_TAILSCALE_AUTOSTART "tailscaleautostart"
#define SER_GLYPHSET "glyphset"
#define SER_INPUTPROMPTS "inputprompts"
#define SER_CLOCKFORMAT "clockformat"
#define SER_DATEFORMAT "dateformat"
#define CURRENT_DEFAULT_VER 2

static StreamingPreferences* s_GlobalPrefs;

Q_GLOBAL_STATIC(QReadWriteLock, s_GlobalPrefsLock)

StreamingPreferences::StreamingPreferences(QQmlEngine *qmlEngine)
    : m_QmlEngine(qmlEngine)
{
    reload();
}

StreamingPreferences* StreamingPreferences::get(QQmlEngine *qmlEngine)
{
    {
        QReadLocker readGuard(s_GlobalPrefsLock);

        // If we have a preference object and it's associated with a QML engine or
        // if the caller didn't specify a QML engine, return the existing object.
        if (s_GlobalPrefs && (s_GlobalPrefs->m_QmlEngine || !qmlEngine)) {
            // The lifetime logic here relies on the QML engine also being a singleton.
            Q_ASSERT(!qmlEngine || s_GlobalPrefs->m_QmlEngine == qmlEngine);
            return s_GlobalPrefs;
        }
    }

    {
        QWriteLocker writeGuard(s_GlobalPrefsLock);

        // If we already have an preference object but the QML engine is now available,
        // associate the QML engine with the preferences.
        if (s_GlobalPrefs) {
            if (!s_GlobalPrefs->m_QmlEngine) {
                s_GlobalPrefs->m_QmlEngine = qmlEngine;
            }
            else {
                // We could reach this codepath if another thread raced with us
                // and created the object while we were outside the pref lock.
                Q_ASSERT(!qmlEngine || s_GlobalPrefs->m_QmlEngine == qmlEngine);
            }
        }
        else {
            s_GlobalPrefs = new StreamingPreferences(qmlEngine);
        }

        return s_GlobalPrefs;
    }
}

StreamingPreferences* StreamingPreferences::clone(QObject* parent) const
{
    // Private ctor reloads from QSettings; we then overwrite with this object's
    // in-memory values so unsaved changes are captured too. The result is a plain
    // (non-singleton, non-QML, non-persisted) copy used for a single session.
    auto* p = new StreamingPreferences(nullptr);

    p->width = width;
    p->height = height;
    p->fps = fps;
    p->bitrateKbps = bitrateKbps;
    p->autoAdjustBitrate = autoAdjustBitrate;
    p->enableVsync = enableVsync;
    p->fractionalVsync = fractionalVsync;
    p->gameOptimizations = gameOptimizations;
    p->playAudioOnHost = playAudioOnHost;
    p->multiController = multiController;
    p->enableMdns = enableMdns;
    p->quitAppAfter = quitAppAfter;
    p->absoluteMouseMode = absoluteMouseMode;
    p->absoluteTouchMode = absoluteTouchMode;
    p->framePacingMode = framePacingMode;
    p->connectionWarnings = connectionWarnings;
    p->configurationWarnings = configurationWarnings;
    p->richPresence = richPresence;
    p->gamepadMouse = gamepadMouse;
    p->detectNetworkBlocking = detectNetworkBlocking;
    p->autoReconnectNoVideo = autoReconnectNoVideo;
    p->matchHostLinkSpeed = matchHostLinkSpeed;
    p->waitForGameOnScreen = waitForGameOnScreen;
    p->clipboardSync = clipboardSync;
    p->shareMicrophone = shareMicrophone;
    p->microphone = microphone;
    p->showPerfOverlay = showPerfOverlay;
    p->overlayPosition = overlayPosition;
    p->overlayLayout = overlayLayout;
    p->overlayFontSize = overlayFontSize;
    p->overlayTransparency = overlayTransparency;
    p->overlayItems = overlayItems;
    p->overlayBarItems = overlayBarItems;
    p->swapMouseButtons = swapMouseButtons;
    p->muteOnFocusLoss = muteOnFocusLoss;
    p->backgroundGamepad = backgroundGamepad;
    p->reverseScrollDirection = reverseScrollDirection;
    p->swapFaceButtons = swapFaceButtons;
    p->keepAwake = keepAwake;
    p->tailscaleAutoStart = tailscaleAutoStart;
    p->packetSize = packetSize;
    p->audioConfig = audioConfig;
    p->videoCodecConfig = videoCodecConfig;
    p->enableHdr = enableHdr;
    p->enableYUV444 = enableYUV444;
    p->videoDecoderSelection = videoDecoderSelection;
    p->windowMode = windowMode;
    p->recommendedFullScreenMode = recommendedFullScreenMode;
    p->uiDisplayMode = uiDisplayMode;
    p->captureSysKeysMode = captureSysKeysMode;
    p->glyphSet = glyphSet;
    p->inputPrompts = inputPrompts;
    p->clockFormat = clockFormat;
    p->dateFormat = dateFormat;

    p->setParent(parent);
    return p;
}

void StreamingPreferences::reload()
{
    QSettings settings;

    int defaultVer = settings.value(SER_DEFAULTVER, 0).toInt();

#ifdef Q_OS_DARWIN
    recommendedFullScreenMode = WindowMode::WM_FULLSCREEN_DESKTOP;
#else
    // Wayland doesn't support modesetting, so use fullscreen desktop mode
    // unless we have a slow GPU (which can take advantage of wp_viewporter
    // to reduce GPU load with lower resolution video streams).
    if (WMUtils::isRunningWayland() && !WMUtils::isGpuSlow()) {
        recommendedFullScreenMode = WindowMode::WM_FULLSCREEN_DESKTOP;
    }
    else {
        recommendedFullScreenMode = WindowMode::WM_FULLSCREEN;
    }
#endif

    width = settings.value(SER_WIDTH, 1280).toInt();
    height = settings.value(SER_HEIGHT, 720).toInt();
    fps = settings.value(SER_FPS, 60).toInt();
    enableYUV444 = settings.value(SER_YUV444, false).toBool();
    bitrateKbps = settings.value(SER_BITRATE, getDefaultBitrate(width, height, fps, enableYUV444)).toInt();
    autoAdjustBitrate = settings.value(SER_AUTOADJUSTBITRATE, true).toBool();
    enableVsync = settings.value(SER_VSYNC, true).toBool();
    // ⚠️ Defaults OFF and must stay that way while this is an experiment: it changes how
    // every frame reaches the screen, and the arrangement it resembles cost three
    // releases the last time it was on by default.
    fractionalVsync = settings.value(SER_FRACTIONALVSYNC, false).toBool();
    enableVrr = settings.value(SER_ENABLEVRR, false).toBool();
    fpsBeforeVrr = settings.value(SER_FPSBEFOREVRR, 0).toInt();
    vrrLatencyMode = VLM_BALANCED;
    if (settings.contains(SER_VRRLATENCYMODE)) {
        bool validMode = false;
        const int savedMode = settings.value(SER_VRRLATENCYMODE).toInt(&validMode);
        if (validMode && savedMode >= VLM_SMOOTH && savedMode <= VLM_LOW_LATENCY) {
            vrrLatencyMode = savedMode;
        }
    }
    smoothVrrFrameTiming = settings.value(SER_SMOOTHVRRFRAMETIMING, true).toBool();
    gameOptimizations = settings.value(SER_GAMEOPTS, true).toBool();
    playAudioOnHost = settings.value(SER_HOSTAUDIO, false).toBool();
    multiController = settings.value(SER_MULTICONT, true).toBool();
    enableMdns = settings.value(SER_MDNS, true).toBool();
    quitAppAfter = settings.value(SER_QUITAPPAFTER, false).toBool();
    absoluteMouseMode = settings.value(SER_ABSMOUSEMODE, false).toBool();
    absoluteTouchMode = settings.value(SER_ABSTOUCHMODE, true).toBool();
    // Frame pacing. Off, or the software Pacer. Migrate from the old boolean, where
    // an enabled toggle meant pacing was wanted at all.
    //
    // ⚠️ And migrate the two values 3.4.0 - 5.1.3 could store that no longer exist,
    // or a stored 2 or 3 would match neither FP_OFF nor FP_ON and read as "not on":
    // silently no pacing, for the two modes whose users had most explicitly asked
    // for it. Legacy 2 was Matched (always software) and 3 was Multiple (hardware
    // only, no software fallback).
    //
    // ⚠️ Multiple lands on FP_ON only when V-Sync is on. Without V-Sync the software
    // Pacer has no reference to pace against, so switching it on there would be a
    // setting that does nothing; with it, software pacing is the closest thing left
    // to the cadence that user chose. enableVsync is read above, which this needs.
    if (settings.contains(SER_FRAMEPACINGMODE)) {
        const int LEGACY_MATCHED = 2, LEGACY_MULTIPLE = 3;
        int stored = settings.value(SER_FRAMEPACINGMODE,
                                    static_cast<int>(FramePacingMode::FP_OFF)).toInt();
        if (stored == LEGACY_MATCHED) {
            stored = FramePacingMode::FP_ON;
        }
        else if (stored == LEGACY_MULTIPLE) {
            stored = enableVsync ? FramePacingMode::FP_ON : FramePacingMode::FP_OFF;
        }
        else if (stored < FramePacingMode::FP_OFF || stored > FramePacingMode::FP_ON) {
            stored = FramePacingMode::FP_OFF;
        }
        framePacingMode = static_cast<FramePacingMode>(stored);
    }
    else {
        framePacingMode = settings.value(SER_FRAMEPACING, false).toBool()
                              ? FramePacingMode::FP_ON
                              : FramePacingMode::FP_OFF;
    }
    connectionWarnings = settings.value(SER_CONNWARNINGS, true).toBool();
    configurationWarnings = settings.value(SER_CONFWARNINGS, true).toBool();
    richPresence = settings.value(SER_RICHPRESENCE, true).toBool();
    gamepadMouse = settings.value(SER_GAMEPADMOUSE, true).toBool();
    detectNetworkBlocking = settings.value(SER_DETECTNETBLOCKING, true).toBool();
    autoReconnectNoVideo = settings.value(SER_AUTORECONNECTNOVIDEO, true).toBool();
    // On by default: once both sides are updated the pair just works, and the whole
    // handshake is skipped when the host is already at the right speed — which is the
    // common case, and costs nothing.
    matchHostLinkSpeed = settings.value(SER_MATCHHOSTLINKSPEED, true).toBool();
    // ⚠️ `matchrefreshrate` is deliberately NOT read any more, and the key is left in the
    // store rather than deleted. It backed "Match refresh rate", removed in 5.5.0: putting
    // the panel on the stream's own rate measured worse than presenting at half rate on a
    // high-refresh panel, reported by the user it was built for. Leaving the key costs
    // nothing and keeps storereset.cpp's fingerprint of pre-5.4.0 installs intact.
    // Off by default: without it StreamLight behaves as it always did, showing the stream as
    // soon as the session is up. Holding the launch screen until the host says the game is on
    // screen is the opt-in, because it is the answer to a problem not everyone has — and a
    // title that opens its own launcher never satisfies it at all.
    waitForGameOnScreen = settings.value(SER_WAITFORGAME, false).toBool();
    clipboardSync = settings.value(SER_CLIPBOARDSYNC, false).toBool();
    shareMicrophone = settings.value(SER_SHAREMICROPHONE, false).toBool();
    microphone = settings.value(SER_MICROPHONE).toString();
    // ── Performance overlay ──────────────────────────────────────────────────
    // On/off migrates through two older shapes: the 4-state profile of 4.x/5.0.0
    // (anything but Off meant on) and, before that, a plain boolean. Neither is
    // written any more, but a user upgrading should not find their overlay gone.
    if (settings.contains(SER_OVERLAYMODE)) {
        showPerfOverlay = settings.value(SER_OVERLAYMODE, 0).toInt() != 0;   // 0 was OM_OFF
    }
    else {
        showPerfOverlay = settings.value(SER_SHOWPERFOVERLAY, false).toBool();
    }
    // Clamped rather than cast blindly: this enum lost its middle value (centre), so a
    // config written by an in-development build can hold a 2 that no longer means anything.
    {
        const int p = settings.value(SER_OVERLAYPOSITION,
                                     static_cast<int>(OverlayPosition::OVP_TOP_LEFT)).toInt();
        overlayPosition = (p == static_cast<int>(OverlayPosition::OVP_TOP_RIGHT))
                          ? OverlayPosition::OVP_TOP_RIGHT
                          : OverlayPosition::OVP_TOP_LEFT;
    }
    overlayLayout = (settings.value(SER_OVERLAYLAYOUT, static_cast<int>(OverlayLayout::OVL_CARD)).toInt()
                     == static_cast<int>(OverlayLayout::OVL_BAR))
                    ? OverlayLayout::OVL_BAR
                    : OverlayLayout::OVL_CARD;
    overlayFontSize = static_cast<OverlayFontSize>(settings.value(SER_OVERLAYFONTSIZE,
                                       static_cast<int>(OverlayFontSize::OFS_MEDIUM)).toInt());
    // 0 = the box as every build so far has drawn it. The card colour already carries
    // a little transparency of its own; this is what the user adds on top.
    overlayTransparency = settings.value(SER_OVERLAYTRANSPARENCY, 0).toInt();
    // The Default preset, the bar's too since 8.3.0. ⚠️ A mask saved by an older build is
    // left alone: the card's old Default (Video, Bitrate, both drops, Latency, Decode, Host
    // metrics) now shows as Custom, with nothing taken away from it.
    overlayItems = settings.value(SER_OVERLAYITEMS, OI_DEFAULT).toInt();
    // ⚠️ Strip the two retired bits, or a mask saved by an older build carries bits no
    // item answers to any more — and a Full chosen there would no longer equal OI_ALL,
    // so the Overlay tab would report Custom to everyone who had picked Full. Bit 11 was
    // OI_PACING (every build up to 5.1.3) and bit 13 was OI_CADENCE (5.1.2 and 5.1.3).
    // Clearing them first makes the Full case fall out on its own, so there is nothing
    // else to special-case.
    overlayItems &= ~((1 << 11) | (1 << 13));
    // The bar's own lines (8.3.0): its Minimal and Full are not the card's, so neither is its
    // choice. Starts on the shared Default, the five figures of issue #47.
    overlayBarItems = settings.value(SER_OVERLAYBARITEMS, OI_DEFAULT).toInt();
    overlayBarItems &= ~((1 << 11) | (1 << 13));
    packetSize = settings.value(SER_PACKETSIZE, 0).toInt();
    swapMouseButtons = settings.value(SER_SWAPMOUSEBUTTONS, false).toBool();
    muteOnFocusLoss = settings.value(SER_MUTEONFOCUSLOSS, false).toBool();
    backgroundGamepad = settings.value(SER_BACKGROUNDGAMEPAD, false).toBool();
    reverseScrollDirection = settings.value(SER_REVERSESCROLL, false).toBool();
    swapFaceButtons = settings.value(SER_SWAPFACEBUTTONS, false).toBool();
    keepAwake = settings.value(SER_KEEPAWAKE, true).toBool();
    tailscaleAutoStart = settings.value(SER_TAILSCALE_AUTOSTART, false).toBool();
    enableHdr = settings.value(SER_HDR, false).toBool();
    captureSysKeysMode = static_cast<CaptureSysKeysMode>(settings.value(SER_CAPTURESYSKEYS,
                                                         static_cast<int>(CaptureSysKeysMode::CSK_OFF)).toInt());
    glyphSet = static_cast<GlyphSet>(settings.value(SER_GLYPHSET,
                                                    static_cast<int>(GlyphSet::GS_AUTO)).toInt());
    inputPrompts = static_cast<InputPrompts>(settings.value(SER_INPUTPROMPTS,
                                                            static_cast<int>(InputPrompts::IP_AUTO)).toInt());
    clockFormat = static_cast<ClockFormat>(settings.value(SER_CLOCKFORMAT,
                                                    static_cast<int>(ClockFormat::CF_24H)).toInt());
    dateFormat = static_cast<DateFormat>(settings.value(SER_DATEFORMAT,
                                                    static_cast<int>(DateFormat::DF_DMY)).toInt());
    audioConfig = static_cast<AudioConfig>(settings.value(SER_AUDIOCFG,
                                                  static_cast<int>(AudioConfig::AC_STEREO)).toInt());
    videoCodecConfig = static_cast<VideoCodecConfig>(settings.value(SER_VIDEOCFG,
                                                  static_cast<int>(VideoCodecConfig::VCC_AUTO)).toInt());
    videoDecoderSelection = static_cast<VideoDecoderSelection>(settings.value(SER_VIDEODEC,
                                                  static_cast<int>(VideoDecoderSelection::VDS_AUTO)).toInt());
    windowMode = static_cast<WindowMode>(settings.value(SER_WINDOWMODE,
                                                        // Try to load from the old preference value too
                                                        static_cast<int>(settings.value(SER_FULLSCREEN, true).toBool() ?
                                                                             recommendedFullScreenMode : WindowMode::WM_WINDOWED)).toInt());
    // StreamLight 3.0 default: maximised — so the gamepad status bar is
    // visible at any screen resolution on first launch. Users can still
    // pick a different mode in Settings > Session > GUI mode.
    uiDisplayMode = static_cast<UIDisplayMode>(settings.value(SER_UIDISPLAYMODE,
                                               static_cast<int>(settings.value(SER_STARTWINDOWED, false).toBool() ? UIDisplayMode::UI_WINDOWED
                                                                                                                  : UIDisplayMode::UI_MAXIMIZED)).toInt());
    // Perform default settings updates as required based on last default version
    if (defaultVer < 1) {
#ifdef Q_OS_DARWIN
        // Update window mode setting on macOS from full-screen (old default) to borderless windowed (new default)
        if (windowMode == WindowMode::WM_FULLSCREEN) {
            windowMode = WindowMode::WM_FULLSCREEN_DESKTOP;
        }
#endif
    }
    if (defaultVer < 2) {
        if (windowMode == WindowMode::WM_FULLSCREEN && WMUtils::isRunningWayland()) {
            windowMode = WindowMode::WM_FULLSCREEN_DESKTOP;
        }
    }

    // Fixup VCC value to the new settings format with codec and HDR separate
    if (videoCodecConfig == VCC_FORCE_HEVC_HDR_DEPRECATED) {
        videoCodecConfig = VCC_AUTO;
        enableHdr = true;
    }
}

void StreamingPreferences::save()
{
    QSettings settings;

    settings.setValue(SER_WIDTH, width);
    settings.setValue(SER_HEIGHT, height);
    settings.setValue(SER_FPS, fps);
    settings.setValue(SER_BITRATE, bitrateKbps);
    settings.setValue(SER_AUTOADJUSTBITRATE, autoAdjustBitrate);
    settings.setValue(SER_VSYNC, enableVsync);
    settings.setValue(SER_FRACTIONALVSYNC, fractionalVsync);
    settings.setValue(SER_ENABLEVRR, enableVrr);
    settings.setValue(SER_FPSBEFOREVRR, fpsBeforeVrr);
    settings.setValue(SER_VRRLATENCYMODE, vrrLatencyMode);
    settings.setValue(SER_SMOOTHVRRFRAMETIMING, smoothVrrFrameTiming);
    settings.setValue(SER_GAMEOPTS, gameOptimizations);
    settings.setValue(SER_HOSTAUDIO, playAudioOnHost);
    settings.setValue(SER_MULTICONT, multiController);
    settings.setValue(SER_MDNS, enableMdns);
    settings.setValue(SER_QUITAPPAFTER, quitAppAfter);
    settings.setValue(SER_ABSMOUSEMODE, absoluteMouseMode);
    settings.setValue(SER_ABSTOUCHMODE, absoluteTouchMode);
    settings.setValue(SER_FRAMEPACINGMODE, static_cast<int>(framePacingMode));
    settings.setValue(SER_CONNWARNINGS, connectionWarnings);
    settings.setValue(SER_CONFWARNINGS, configurationWarnings);
    settings.setValue(SER_RICHPRESENCE, richPresence);
    settings.setValue(SER_GAMEPADMOUSE, gamepadMouse);
    settings.setValue(SER_PACKETSIZE, packetSize);
    settings.setValue(SER_DETECTNETBLOCKING, detectNetworkBlocking);
    settings.setValue(SER_AUTORECONNECTNOVIDEO, autoReconnectNoVideo);
    settings.setValue(SER_MATCHHOSTLINKSPEED, matchHostLinkSpeed);
    settings.setValue(SER_WAITFORGAME, waitForGameOnScreen);
    settings.setValue(SER_CLIPBOARDSYNC, clipboardSync);
    settings.setValue(SER_SHAREMICROPHONE, shareMicrophone);
    settings.setValue(SER_MICROPHONE, microphone);
    settings.setValue(SER_SHOWPERFOVERLAY, showPerfOverlay);
    settings.setValue(SER_OVERLAYPOSITION, static_cast<int>(overlayPosition));
    settings.setValue(SER_OVERLAYLAYOUT, static_cast<int>(overlayLayout));
    settings.setValue(SER_OVERLAYFONTSIZE, static_cast<int>(overlayFontSize));
    settings.setValue(SER_OVERLAYTRANSPARENCY, overlayTransparency);
    settings.setValue(SER_OVERLAYITEMS, overlayItems);
    settings.setValue(SER_OVERLAYBARITEMS, overlayBarItems);
    // ⚠️ Removed, not left alone: reload() prefers the old key when it is present, so a
    // stale one would keep overriding the new setting on every launch and the on/off
    // switch would look like it never took. Dropping it retires the migration for good.
    settings.remove(SER_OVERLAYMODE);
    settings.setValue(SER_AUDIOCFG, static_cast<int>(audioConfig));
    settings.setValue(SER_HDR, enableHdr);
    settings.setValue(SER_YUV444, enableYUV444);
    settings.setValue(SER_VIDEOCFG, static_cast<int>(videoCodecConfig));
    settings.setValue(SER_VIDEODEC, static_cast<int>(videoDecoderSelection));
    settings.setValue(SER_WINDOWMODE, static_cast<int>(windowMode));
    settings.setValue(SER_UIDISPLAYMODE, static_cast<int>(uiDisplayMode));
    settings.setValue(SER_DEFAULTVER, CURRENT_DEFAULT_VER);
    settings.setValue(SER_SWAPMOUSEBUTTONS, swapMouseButtons);
    settings.setValue(SER_MUTEONFOCUSLOSS, muteOnFocusLoss);
    settings.setValue(SER_BACKGROUNDGAMEPAD, backgroundGamepad);
    settings.setValue(SER_REVERSESCROLL, reverseScrollDirection);
    settings.setValue(SER_SWAPFACEBUTTONS, swapFaceButtons);
    settings.setValue(SER_CAPTURESYSKEYS, captureSysKeysMode);
    settings.setValue(SER_KEEPAWAKE, keepAwake);
    settings.setValue(SER_TAILSCALE_AUTOSTART, tailscaleAutoStart);
    settings.setValue(SER_GLYPHSET, static_cast<int>(glyphSet));
    settings.setValue(SER_INPUTPROMPTS, static_cast<int>(inputPrompts));
    settings.setValue(SER_CLOCKFORMAT, static_cast<int>(clockFormat));
    settings.setValue(SER_DATEFORMAT, static_cast<int>(dateFormat));
}

QColor StreamingPreferences::overlayBoxColorValue() const
{
    // The app's card colour (8.3.0; #18181a before), with the user's transparency applied on
    // top of the 8% the design already carries. Clamped rather than trusted: the value comes
    // out of QSettings and a hand-edited registry is not a reason to produce an invalid alpha.
    const int t = qBound(0, overlayTransparency, 95);
    const int alpha = qRound(0xEB * (100 - t) / 100.0);
    return QColor(0x0F, 0x15, 0x19, alpha);
}

qreal StreamingPreferences::overlaySizeFactor() const
{
    switch (overlayFontSize) {
    case OFS_SMALL: return 0.85;
    case OFS_LARGE: return 1.2;
    case OFS_MEDIUM:
    default:        return 1.0;
    }
}

int StreamingPreferences::getMaxBitrate(int videoCodecConfig)
{
    if (videoCodecConfig == VCC_FORCE_PYROWAVE) {
        return 3000000;
    }
    return 500000;
}

int StreamingPreferences::getDefaultBitrate(int width, int height, int fps, bool yuv444)
{
    // Don't scale bitrate linearly beyond 60 FPS. It's definitely not a linear
    // bitrate increase for frame rate once we get to values that high.
    float frameRateFactor = (fps <= 60 ? fps : (qSqrt(fps / 60.f) * 60.f)) / 30.f;

    // TODO: Collect some empirical data to see if these defaults make sense.
    // We're just using the values that the Shield used, as we have for years.
    static const struct resTable {
        int pixels;
        int factor;
    } resTable[] {
        { 640 * 360, 1 },
        { 854 * 480, 2 },
        { 1280 * 720, 5 },
        { 1920 * 1080, 10 },
        { 2560 * 1440, 20 },
        { 3840 * 2160, 40 },
        { -1, -1 },
    };

    // Calculate the resolution factor by linear interpolation of the resolution table
    float resolutionFactor;
    int pixels = width * height;
    for (int i = 0;; i++) {
        if (pixels == resTable[i].pixels) {
            // We can bail immediately for exact matches
            resolutionFactor = resTable[i].factor;
            break;
        }
        else if (pixels < resTable[i].pixels) {
            if (i == 0) {
                // Never go below the lowest resolution entry
                resolutionFactor = resTable[i].factor;
            }
            else {
                // Interpolate between the entry greater than the chosen resolution (i) and the entry less than the chosen resolution (i-1)
                resolutionFactor = ((float)(pixels - resTable[i-1].pixels) / (resTable[i].pixels - resTable[i-1].pixels)) * (resTable[i].factor - resTable[i-1].factor) + resTable[i-1].factor;
            }
            break;
        }
        else if (resTable[i].pixels == -1) {
            // Never go above the highest resolution entry
            resolutionFactor = resTable[i-1].factor;
            break;
        }
    }

    if (yuv444) {
        // This is rough estimation based on the fact that 4:4:4 doubles the amount of raw YUV data compared to 4:2:0
        resolutionFactor *= 2;
    }

    return qRound(resolutionFactor * frameRateFactor) * 1000;
}

int StreamingPreferences::getDefaultPyroWaveBitrate(int width, int height, int fps, bool yuv444, bool hdr)
{
    // Match the author recommendation shown by calibration without running it.
    return pyroWaveRecommendedKbps(width, height, fps, yuv444, hdr);
}
