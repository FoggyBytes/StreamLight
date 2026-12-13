import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.2
import QtQuick.Controls.Material 2.2
import QtQuick.Window 2.2

import StreamingPreferences 1.0
import ComputerManager 1.0
import SdlGamepadKeyNavigation 1.0
import SystemProperties 1.0
import ShortcutManager 1.0
import AppUpdate 1.0
import LogsAndCache 1.0
import UiSound 1.0
import SteamArtwork 1.0
import GameArt 1.0
import SignInLaunch 1.0
import TvLink 1.0
import QtQuick.Dialogs as QD

// SettingsScreen — Xbox-style flat settings panel.
// Tabs: see _tabs below (nine since 6.4.0, when Decoder joined Video).
// Each tab body is a Column of "sections"; each section is a header label
// (uppercase, dim) followed by a panel of rows. Each row has a label on the
// left and a control on the right.
// Root is FocusScope (not Item) — required for activeFocus propagation from
// the Loader above to the controls inside (TabBar, switches, dropdowns).
FocusScope {
    id: settingsScreen
    anchors.fill: parent
    focus: true

    /*
     * The interface scale, arriving late: this page was written in fixed pixels while the
     * host page and every dialog already grew with the window, so on a large screen a row
     * label here was drawn at 16 px next to a dialog drawing the same label at 26.
     *
     * ⚠️ Theme.uiScale, which is the SHELL's width/1330, and not a local width/1330 the way
     * AppsScreen and HostStage compute theirs. This page is the one a dialog opens on top
     * of, and the two have to agree exactly or the popup lands at a different size than the
     * page under it — which is the thing 5.0.0 set out to fix.
     *
     * What deliberately does NOT go through this: hairlines and 1 px separators (a hairline
     * is a hairline at every scale — same rule AppsScreen and AppSettingsDialog already
     * follow, and `_px(1)` appears nowhere in this repo), and the overlay preview, whose
     * numbers are the overlay's real on-stream metrics rather than interface chrome.
     */
    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }

    /*
     * The hairline between two rows in a card.
     *
     * ⚠️ This exact Rectangle was written out 41 times — same width expression, same inset,
     * same colour, once per row boundary on the whole screen. Forty-one copies of one
     * decision is forty-one chances for the forty-second to be made differently, and this
     * repository has already paid for that: §60 found 45 separators left behind by a
     * conversion that had edited the assignments and missed the operands.
     *
     * ⚠️ It reads Theme directly and takes nothing from the screen around it. An inline
     * component has its own scope, so reaching for `settingsScreen` from in here is exactly
     * the kind of outer-id access that resolves in some builds and not others; a singleton
     * is always in scope. The two roundings are kept separate (16 and 32, not inset × 2)
     * because Math.round(32u) and 2 × Math.round(16u) disagree by a pixel at some scales,
     * and the point of this change is that nothing moves.
     *
     * The hairline stays 1 physical pixel at every scale — a hairline is a hairline — which
     * is the same rule the rest of the screen follows.
     */
    component RowSeparator: Rectangle {
        width: parent ? parent.width - Math.round(32 * Theme.uiScale) : 0
        x: Math.round(16 * Theme.uiScale)
        height: 1
        color: Theme.line
    }

    /*
     * The palette — Theme's, and no longer a copy of it.
     *
     * ⚠️ These seven were literals (#1a1a1a, #2a2a2a, #f0f0f0, #707070 …) while every other
     * screen in the app read Theme. That was not only duplication. Theme's neutrals are COOL,
     * carrying a trace of blue — #0f1519, #a2b2ba, #75878f — and flat greys are not: this
     * screen was therefore a measurably different temperature from the one it had just been
     * opened over, across 257 sites. Pointing the names at the tokens corrects all 257 without
     * editing one of them.
     *
     * The names stay because they are read everywhere; what they MEAN is now defined once, in
     * theme.h, together with the rest of the interface.
     */
    // (`_bg2`, the cards' 75% Theme.card, went in 9.0.0: the cards are glass — SettingsCardGlass.)
    readonly property color _border:    Theme.line
    readonly property color _text:      Theme.text
    readonly property color _textDim:   Theme.text2
    /*
     * ⚠️ Was #707070, which measures 3.51:1 against the row fill — below the 4.5:1 that text
     * of this size needs. It is the colour of the uppercase SECTION HEADERS on every tab, so
     * what failed the threshold was the wayfinding. Theme.text3 was lightened to 5:1 for
     * exactly this; do not point this back at a literal.
     */
    readonly property color _textMut:   Theme.text3
    /*
     * ⚠️ Three colour aliases used to live here: a "green", a "green locked" and a "focus".
     * All three resolved to `Theme.accent` — one colour under three names, left over from when
     * the accent WAS green. So this screen carried a token whose name said green while it
     * painted cyan, plus two more that were aliases of an alias. The call sites now say
     * `Theme.accent`, which is what all three always meant.
     */

    // (The fill every button in this screen sat on — _btnBg, _btnBgHover, _btnBgFocus, _btnBgSel,
    //  _btnLineSel, _btnFocusBd — went on 25/11/2026: MiniButton, the link buttons and the choice
    //  rows are drawn by ReliefFill now, like every button of the app.)
    // The leverage: these two are read 57 times across the tabs, so scaling the definitions
    // scales 57 rows without touching one of them.
    readonly property int   _rowHeight: _px(58)
    readonly property int   _rowHeightTall: _px(76)

    // ── Host link speed (4.6.0) ───────────────────────────────────────────────
    // Filled from SystemProperties.localLinkInfo() when the screen opens. Read once:
    // the cable doesn't change while you're reading a settings page, and re-probing on
    // a timer would be motion for its own sake.
    property string _linkDetail: qsTr("Checking this device's connection…")
    property string _linkPill:   qsTr("Checking…")
    property bool   _linkUsable: false

    function _refreshLocalLink() {
        var info = SystemProperties.localLinkInfo()
        _linkUsable = info.usable === true

        if (_linkUsable) {
            var speed = info.mbps >= 1000 ? (info.mbps / 1000) + " Gbps" : info.mbps + " Mbps"
            _linkPill = speed
            _linkDetail = StreamingPreferences.matchHostLinkSpeed
                ? qsTr("%1 at %2").arg(info.adapter).arg(speed)
                : qsTr("%1 at %2 · hosts are left as they are").arg(info.adapter).arg(speed)
            return
        }

        // The reason comes from the probe itself, so the wording always matches the
        // actual cause rather than a guess made here.
        _linkPill = qsTr("Not available")
        _linkDetail = info.reason && info.reason.length > 0
            ? info.reason.charAt(0).toUpperCase() + info.reason.slice(1) + "."
            : qsTr("The wired connection could not be identified")
    }

    // Read by AppShell to show the "X · Default" status-bar prompt.
    property bool bitrateNonDefault: false
    // ⚠️ Only on the Video tab, where the bitrate is (review 26/11/2026: "D Default" was offered on
    // all nine tabs, and pressing it on About changed a value out of sight).
    // S33 (G1.6): and only with the focus on the bitrate's row — X is the other action of the row in
    // focus, so it was offered on every row of the tab.
    readonly property bool bitrateResettable: bitrateNonDefault && tabBar.currentIndex === _ti("video")
                                              && bitrateSlider.activeFocus

    // Active host-profile context (set by AppShell when Settings is opened from a
    // host with an active profile). Rows whose key the profile overrides are shown
    // greyed + disabled, since editing them here wouldn't affect that host.
    // Direct per-key bindings (not a function) so they react when the map is set.
    // Host context for the StreamTweak tab and for the settings that depend on it. Set by
    // AppShell when Settings opens; see the note beside _settingsHostModel there.
    property var    hostModel: null
    property string hostName: ""
    property int    hostIndex: -1
    property bool   hostStreamTweakEnabled: true

    property var    activeProfileOverride: ({})
    property string activeProfileName: ""
    // Set by AppShell: a panel opened here (the accent palette) lends its prompts to its bar.
    property var    appShell: null

    // One lock per setting, not one for the pair: a profile that pins only the frame
    // rate used to grey out the global resolution as well, which said something untrue
    // about what the profile was actually holding.
    readonly property bool _lockRes:         activeProfileOverride && activeProfileOverride.width !== undefined
    readonly property bool _lockFps:         activeProfileOverride && activeProfileOverride.fps !== undefined
    readonly property bool _lockBitrate:     activeProfileOverride && activeProfileOverride.bitrate !== undefined
    readonly property bool _lockHdr:         activeProfileOverride && activeProfileOverride.hdr !== undefined
    readonly property bool _lockYuv444:      activeProfileOverride && activeProfileOverride.yuv444 !== undefined
    readonly property bool _lockCodec:       activeProfileOverride && activeProfileOverride.codec !== undefined
    readonly property bool _lockFramePacing: activeProfileOverride && activeProfileOverride.framepacing !== undefined
    readonly property bool _lockAudio:       activeProfileOverride && activeProfileOverride.audio !== undefined
    readonly property bool _lockMatchLink:   activeProfileOverride && activeProfileOverride.matchlink !== undefined
    readonly property bool _lockDisplayMode: activeProfileOverride && activeProfileOverride.displaymode !== undefined

    // Settings that cannot do anything without StreamTweak on the host. Greyed with the
    // reason rather than left live and inert — an inert switch is indistinguishable from a
    // broken one. Only when a host is actually in context: with none, hostStreamTweakEnabled
    // stays true and nothing greys.
    readonly property bool _stOff: !hostStreamTweakEnabled
    readonly property string _stOffWhy: hostName.length > 0
        ? qsTr("StreamTweak is switched off for %1 — turn it on from its card: StreamTweak, then Setup.").arg(hostName)
        : qsTr("StreamTweak is switched off for this host — turn it on from its card: StreamTweak, then Setup.")
    readonly property bool _lockVsync:       activeProfileOverride && activeProfileOverride.vsync !== undefined

    // Latest-release tags, looked up once per Settings open. The lookup lives in AppUpdate
    // (backend/appupdate.h), not here: the self-update needs the installer asset out of the
    // same StreamLight response, and a QML copy of the request beside it would be two.
    readonly property string streamLightLatest: AppUpdate.latestStreamLight

    // PyroWave moves the whole bitrate scale (6.4.0, as in Nonary's vrr18): its own default
    // (the codec author's "good quality" figure), 5 Mbps steps, and the ceiling from
    // StreamingPreferences.getMaxBitrate(). Every default below goes through _defaultBitrate.
    readonly property bool _pyroWave: StreamingPreferences.videoCodecConfig === StreamingPreferences.VCC_FORCE_PYROWAVE
    function _defaultBitrate(w, h, fps) {
        return _pyroWave
            ? StreamingPreferences.getDefaultPyroWaveBitrate(w, h, fps, StreamingPreferences.enableYUV444,
                                                             StreamingPreferences.enableHdr)
            : StreamingPreferences.getDefaultBitrate(w, h, fps, StreamingPreferences.enableYUV444)
    }

    // Sets the stream frame rate the way the Frame rate row does: the bitrate follows when it
    // is on automatic. One place, for the VRR pill and for switching VRR on and off (7.0.0).
    function _setFps(f) {
        if (!f || StreamingPreferences.fps === f) return
        StreamingPreferences.fps = f
        if (StreamingPreferences.autoAdjustBitrate) {
            StreamingPreferences.bitrateKbps = _defaultBitrate(StreamingPreferences.width, StreamingPreferences.height, f)
            if (bitrateSlider) bitrateSlider.value = StreamingPreferences.bitrateKbps
        }
        StreamingPreferences.save()
    }

    /*
     * VRR switched on or off (7.0.0). On: the recommended rate is selected and the rate it
     * replaces is remembered (StreamingPreferences.fpsBeforeVrr, saved, so it survives a
     * restart). Off: that rate comes back — but only if the recommended one is still the one
     * in use; a rate the user chose with VRR on is theirs and stays.
     */
    function _applyVrrRate(on) {
        var rec = _vrrRec.fps || 0
        if (rec <= 0) return
        if (on) {
            if (StreamingPreferences.fps !== rec) {
                StreamingPreferences.fpsBeforeVrr = StreamingPreferences.fps
                _setFps(rec)
            }
        } else {
            if (StreamingPreferences.fps === rec && StreamingPreferences.fpsBeforeVrr > 0)
                _setFps(StreamingPreferences.fpsBeforeVrr)
            StreamingPreferences.fpsBeforeVrr = 0
        }
    }

    function resetBitrateToDefault() {
        if (!bitrateSlider) return
        var def = _defaultBitrate(StreamingPreferences.width, StreamingPreferences.height,
                                  StreamingPreferences.fps)
        StreamingPreferences.bitrateKbps       = def
        StreamingPreferences.autoAdjustBitrate = true
        bitrateSlider.value                    = def
        // Explicit: if the bitrate was already at the default, only autoAdjustBitrate moved and
        // the slider's debounce would never be armed.
        StreamingPreferences.save()
    }

    // LB/RB cycle tabs; X (Menu) resets the bitrate when non-default.
    Keys.onPressed: function(event) {
        // Two pairs, one meaning here: the shoulders now send their own F16/F17 (they used
        // to send PageUp/PageDown, which collided with the host cycle on Home — see
        // sdlgamepadkeynavigation.cpp), while PgUp/PgDn stay for the keyboard and for the
        // status-bar tab arrows, which drive this through simulateKey.
        //
        // ⚠️ The ring WRAPS, and it did not. There were ten tabs (nine since 6.4.0) reachable only by LB/RB, and
        // the cycle stopped dead at each end — so from About back to Video was nine presses
        // of LB, and from Video to About nine of RB, for two tabs that are adjacent in the
        // ring. A mouse could always jump straight to any tab by clicking it; the pad, which
        // is how this app is actually driven on a handheld, was the input that had to walk.
        // Wrapping makes the worst case five presses instead of nine, and costs a modulo.
        if (event.key === Qt.Key_PageUp || event.key === Qt.Key_F16) {
            tabBar.currentIndex = (tabBar.currentIndex - 1 + tabBar.count) % tabBar.count
            event.accepted = true
        } else if (event.key === Qt.Key_PageDown || event.key === Qt.Key_F17) {
            tabBar.currentIndex = (tabBar.currentIndex + 1) % tabBar.count
            event.accepted = true
        } else if ((event.key === Qt.Key_Menu || event.key === Qt.Key_X)
                   && settingsScreen.bitrateResettable) {
            // X on the keyboard too (1:1 with the pad); D went with the extra letters (G1 D5).
            settingsScreen.resetBitrateToDefault()
            event.accepted = true
        }
    }

    // Focus the first control of the given tab (so D-pad starts inside the body).
    function focusFirstControl(idx) {
        switch (_tabs[idx] ? _tabs[idx].key : "") {
            case "video":       if (resolutionSelector)    resolutionSelector.forceActiveFocus();    break
            case "audio":       if (audioConfigSelector)   audioConfigSelector.forceActiveFocus();   break
            case "input":       if (swapFaceSwitch)        swapFaceSwitch.forceActiveFocus();        break
            case "network":     if (mdnsSwitch)            mdnsSwitch.forceActiveFocus();            break
            case "interface":   if (themeModeSelector)     themeModeSelector.forceActiveFocus();     break
            // The TV's first button, whichever the state shows (none while the service starts).
            case "tv":
                if (tvSetupBtn && tvSetupBtn.visible)      tvSetupBtn.forceActiveFocus()
                else if (tvPowerBtn && tvPowerBtn.visible) tvPowerBtn.forceActiveFocus()
                break
            case "overlay":     if (startShowSelector)     startShowSelector.forceActiveFocus();     break
            case "shortcuts":
                if (padComboRepeater.count > 0) padComboRepeater.itemAt(0).firstControl.forceActiveFocus()
                break
            // Update now first when there is one: it is the only thing on this tab that changes,
            // and the startup prompt's Yes lands here to press it. A stray press only downloads
            // — installing is a second, separate press.
            case "about":
                if (aboutSlUpdateBtn && aboutSlUpdateBtn.visible) aboutSlUpdateBtn.forceActiveFocus()
                else if (aboutSlGithubBtn)                        aboutSlGithubBtn.forceActiveFocus()
                break
        }
    }

    // Opened from the startup update prompt (AppShell). Focus follows through focusFirstControl,
    // which the screen's own activation calls with the current tab — so setting the tab is all.
    function showAbout() {
        tabBar.currentIndex = _ti("about")
        Qt.callLater(function() { focusFirstControl(_ti("about")) })
    }

    // Re-focus on every activation (the Loader transfers focus AFTER ctor).
    onActiveFocusChanged: {
        if (activeFocus && !_refocusing) {
            Qt.callLater(function() { focusFirstControl(tabBar.currentIndex) })
        }
    }

    /*
     * Focus handed back to a known control, not an activation. When the control that held it
     * was destroyed meanwhile (the Shortcuts rows are rebuilt on every change), the page has no
     * focus at all by the time its replacement takes it — which reads above as the page being
     * activated, and sent the pad to the tab's first row a beat later.
     */
    property bool _refocusing: false
    function _refocus(item) {
        if (!item || !item.visible || !item.enabled) return
        _refocusing = true
        item.forceActiveFocus()
        _refocusing = false
    }

    /*
     * The pad's Settings grammar — D-pad up/down as Shift+Tab/Tab, A as Space — only while the
     * focus is on this page itself (8.0.0). It used to hold for as long as Settings existed, so
     * every popup opened over it (palette, custom frame rate, the keyboard, a confirmation) got
     * Tab and Space instead of the arrows and Return it gets everywhere else, and each had to
     * learn both. Popups live in the overlay, outside this page, so the focus going into one
     * turns the grammar off and coming back turns it on.
     */
    readonly property bool _navHere: {
        for (var p = settingsScreen.Window.activeFocusItem; p; p = p.parent)
            if (p === settingsScreen) return true
        return false
    }
    on_NavHereChanged: SdlGamepadKeyNavigation.setUiNavMode(_navHere)

    Component.onCompleted: {
        SdlGamepadKeyNavigation.setUiNavMode(_navHere)
        Qt.callLater(function() { focusFirstControl(tabBar.currentIndex) })
        AppUpdate.checkLatest()
        _refreshLocalLink()
    }

    /*
     * ⚠️ This save() is a backstop, not the mechanism — the selectors and switches persist on
     * the change itself.
     *
     * It does run more often than "at exit" would suggest: AppShell's settingsLoader is
     * `active: currentPage === 2`, so leaving this page destroys the screen and saves. What it
     * cannot cover is the app being killed while still standing on it, and that is not a corner
     * case — it is how "matchHostLinkSpeed doesn't stick" was found, in a release where the app
     * dying was a normal way for it to end.
     *
     * save() writes the whole preference set, so calling it from one control persists any other
     * pending change too. That is why it is cheap to call everywhere and why nothing here needs
     * to be selective about it.
     */
    Component.onDestruction: {
        SdlGamepadKeyNavigation.setUiNavMode(false)
        StreamingPreferences.save()
    }

    /*
     * What the Resolution and Frame rate rows offer (5.5.0): our four presets each, plus
     * whatever this machine's displays report — see SystemProperties::videoOptions() and
     * settings/videooptions.h.
     *
     * Read once into a property rather than called per binding: it is the same answer every
     * time (refreshDisplays() runs at startup and nothing calls it again), and three
     * selectors plus two captions read it.
     */
    readonly property var _video: SystemProperties.videoOptions()

    // VRR (6.0.0): the stream rate recommended for this display, { fps, refreshHz } or an
    // empty map. Advisory only — it never rewrites the saved frame rate, and the FPS strip
    // still comes from _video. See SystemProperties::vrrRecommendation().
    readonly property var _vrrRec: SystemProperties.vrrRecommendation()

    // VRR commands the rows it depends on (6.0.0). While it would really run, Display mode,
    // V-Sync, Frame pacing and Fractional V-Sync show the value the session will use and
    // lock; the stored values are untouched and come back when VRR is off. It is the rule
    // Frame pacing already follows with V-Sync off: a row says what will happen.
    //
    // ⚠️ Not active above the display's refresh: Session refuses VRR there and runs fixed
    // V-sync with the saved display mode and Fractional V-Sync, so locking the rows would
    // make them lie. The VRR row says so instead (§73.14).
    readonly property bool _vrrOverRate: StreamingPreferences.fps > (settingsScreen._vrrRec.refreshHz || 100000)
    readonly property bool _vrrActive:   StreamingPreferences.enableVsync && StreamingPreferences.enableVrr
                                         && !settingsScreen._vrrOverRate

    // "This display: 165 Hz", or the plural when there is more than one panel attached.
    // Empty when SDL never got far enough to say — the rows then drop their caption line
    // rather than print a heading with nothing under it.
    function _displayHint(value) {
        if (!value || value.length === 0) return ""
        return settingsScreen._video.displays > 1
               ? qsTr("Your displays: %1").arg(value)
               : qsTr("This display: %1").arg(value)
    }

    // Manual resolution entry — opened by the "Custom" pill in the Video tab.
    CustomResolutionDialog {
        id: customResDialog
        appShell: settingsScreen.appShell
        onResolutionChosen: function(w, h) {
            if (StreamingPreferences.width !== w || StreamingPreferences.height !== h) {
                StreamingPreferences.width  = w
                StreamingPreferences.height = h
                if (StreamingPreferences.autoAdjustBitrate) {
                    StreamingPreferences.bitrateKbps = settingsScreen._defaultBitrate(w, h, StreamingPreferences.fps)
                    bitrateSlider.value = StreamingPreferences.bitrateKbps
                }
                StreamingPreferences.save()
            }
        }
    }

    // Manual frame-rate entry — the twin of the above, opened by the "Custom" pill on the
    // Frame rate row. New in 5.5.0: until then the strip was a closed list and a value
    // outside it could only arrive from the settings store we used to share with Moonlight.
    CustomFrameRateDialog {
        id: customFpsDialog
        appShell: settingsScreen.appShell
        onFrameRateChosen: function(fps) {
            if (StreamingPreferences.fps !== fps) {
                StreamingPreferences.fps = fps
                if (StreamingPreferences.autoAdjustBitrate) {
                    StreamingPreferences.bitrateKbps = settingsScreen._defaultBitrate(
                        StreamingPreferences.width, StreamingPreferences.height, fps)
                    bitrateSlider.value = StreamingPreferences.bitrateKbps
                }
                StreamingPreferences.save()
            }
        }
    }

    // The accent palette (7.0.0), opened by the Accent colour button in Settings → Interface.
    // It previews on the cursor and saves only on A — see AccentPaletteDialog.
    AccentPaletteDialog {
        id: accentPaletteDialog
        appShell: settingsScreen.appShell
    }

    // Settings → TV (8.4.0): pairing an LG TV. The focus goes back to the button that opened it
    // (the Repeater above) — and when that button has gone with the pairing (Set up a TV becomes
    // the TV's own card), to the tab's first control, a beat after the Repeater has tried.
    TvPairDialog {
        id: tvPairDialog
        appShell: settingsScreen.appShell
        onClosed: {
            TvLink.resetPair()
            Qt.callLater(function() {
                Qt.callLater(function() {
                    var f = settingsScreen.Window.activeFocusItem
                    if (settingsScreen.visible && (!f || !f.visible))
                        settingsScreen.focusFirstControl(settingsScreen._ti("tv"))
                })
            })
        }
    }

    // Minutes after midnight as the clock shows them — 24-hour or AM/PM, like the header.
    function _hm(minutes) {
        var d = new Date(2000, 0, 1, Math.floor(minutes / 60), minutes % 60)
        return Qt.formatTime(d, StreamingPreferences.clockFormat === StreamingPreferences.CF_12H
                                ? "h:mm AP" : "HH:mm")
    }

    /*
     * A time of day in quarter hours (7.0.0, the automatic theme's set hours). ◀/▶ on the pad
     * and the keyboard, the chevrons with the mouse; drawn like a SegmentedSelector's container,
     * focus ring included, so it reads as one of the row's controls.
     * ⚠️ An inline component cannot see this file's ids: it formats the time itself.
     */
    component TimeStepper: FocusScope {
        id: ts
        property int minutes: 0
        signal stepped(int minutes)

        readonly property real _u: Theme.uiScale
        function _px(n) { return Math.round(n * _u) }
        function _step(d) { ts.stepped(((ts.minutes + d * 15) % 1440 + 1440) % 1440) }
        function _text() {
            var d = new Date(2000, 0, 1, Math.floor(ts.minutes / 60), ts.minutes % 60)
            return Qt.formatTime(d, StreamingPreferences.clockFormat === StreamingPreferences.CF_12H
                                    ? "h:mm AP" : "HH:mm")
        }

        activeFocusOnTab: true
        implicitHeight: _px(36)
        implicitWidth: tsRow.implicitWidth + _px(8)
        width: implicitWidth
        height: implicitHeight

        readonly property bool _keyFocused: activeFocus && SdlGamepadKeyNavigation.inputMode !== "pointer"
        Keys.onLeftPressed:  function(event) { ts._step(-1); event.accepted = true }
        Keys.onRightPressed: function(event) { ts._step(1);  event.accepted = true }

        // The strip of a SegmentedSelector, in glass (05/11/2026).
        Rectangle {
            anchors.fill: parent
            radius: ts._px(8)
            color: ts._keyFocused ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.06)
                                  : Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.05)
            FocusGlow { anchors.fill: parent; radius: parent.radius; visible: ts._keyFocused }
        }

        Row {
            id: tsRow
            anchors.centerIn: parent
            spacing: ts._px(2)

            Repeater {
                model: [-1, 0, 1]
                delegate: Item {
                    required property int modelData
                    width: modelData === 0 ? Math.max(ts._px(74), timeText.implicitWidth + ts._px(12)) : ts._px(30)
                    height: ts._px(30)

                    Text {
                        id: timeText
                        anchors.centerIn: parent
                        text: modelData === 0 ? ts._text() : (modelData < 0 ? "‹" : "›")
                        color: modelData === 0 ? Theme.text : (arrowMouse.containsMouse ? Theme.text : Theme.text2)
                        font.family: Theme.family
                        font.pixelSize: modelData === 0 ? Theme.pxBody : Theme.pxTitle
                        font.weight: modelData === 0 ? Font.DemiBold : Font.Normal
                    }
                    MouseArea {
                        id: arrowMouse
                        anchors.fill: parent
                        enabled: modelData !== 0
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { ts.forceActiveFocus(); ts._step(modelData) }
                    }
                }
            }
        }
    }

    /*
     * Focus goes back where it was when a popup closes (08/10/2026). NavigableDialog hands it to
     * the stack, and Settings then gave it to its first row and scrolled to the top: closing the
     * accent palette from Settings → Interface left the pad at "Optimize game settings". So each
     * popup of this screen remembers the focused row as it opens and gives it back as it closes —
     * a beat later (callLater), after the dialog's own onClosed has run. Connections, not an
     * onClosed on the instances: those would replace the dialogs' own handlers.
     * ⚠️ A popup added to this screen goes in this list too — a Popup, that is: logFolderDialog is
     * the native folder picker (QtQuick.Dialogs), which has neither signal and keeps the focus
     * where it was by itself.
     */
    property Item _focusBeforePopup: null
    Repeater {
        model: [customResDialog, customFpsDialog, accentPaletteDialog, tailscaleRestartDialog,
                uiModeRestartDialog, pyroWaveNoticeDialog, clearLogsDialog, clearCoversDialog,
                tailscaleStopNoticeDialog, kbCaptureDialog, padCaptureDialog, tvPairDialog]
        delegate: Item {
            visible: false
            Connections {
                target: modelData
                function onAboutToShow() { settingsScreen._focusBeforePopup = settingsScreen.Window.activeFocusItem }
                function onClosed() {
                    var f = settingsScreen._focusBeforePopup
                    settingsScreen._focusBeforePopup = null
                    if (f && settingsScreen.visible)
                        Qt.callLater(function() { settingsScreen._refocus(f) })
                }
            }
        }
    }

    Item {
        id: header
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: settingsScreen._px(24)
        anchors.leftMargin: settingsScreen._px(30)
        anchors.rightMargin: settingsScreen._px(30)
        /*
         * The title alone. It used to carry a line under it describing what the screen is
         * for, which is what the tabs below already say, one word each.
         *
         * ⚠️ 56 is a floor, not a spare-looking number, and the title is centred in it rather
         * than sitting at the top with the removed line's space left under it. The clock is
         * 60px tall and pinned at y22 by the shell, so anything full-width has to start below
         * y82 — at 40 the tab bar rose to y72 and "About" ran under the date. At 56 the tabs
         * start at 88, and centring puts the title's own centre on 52, which is the clock's:
         * the two ends of the band read as one line instead of two things at two heights.
         */
        height: settingsScreen._px(56)

        Label {
            id: headerTitle
            text: qsTr("Settings")
            font.family: Theme.family
            font.pixelSize: Theme.pxH1
            font.bold: true
            color: settingsScreen._text
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
        }

        // (The clock is the shell's — see StatusCluster in AppShell.)
    }

    /*
     * The tabs, declared once.
     *
     * ⚠️ This used to be ten TabButtons written out in full — 302 lines of the same 25, with
     * the tab's own position hardcoded into it thirty times as `tabBar.currentIndex === N`.
     * Every one of those numbers had to be right, and had to stay right if a tab were ever
     * inserted or moved: the underline, the label colour and the logo's opacity each carried
     * their own copy of "which tab am I". Inside a Repeater the delegate is handed `index`,
     * so the question answers itself and inserting a tab is a line in this list.
     *
     * `key` is how the rest of this file names a tab (6.4.0): the bodies, focusFirstControl and
     * the content height all ask _ti("network") instead of carrying a number. Removing Decoder
     * shifted every index after it, and with numbers that is six silent edits to get right.
     *
     * `icon` instead of `label` gives the StreamTweak tab: it is the companion product's own
     * mark, not ours, and it is a mark rather than a word because "STREAMTWEAK" is eleven
     * characters — the longest label in the app — and TabBar gives every tab an equal slot,
     * so it sat flush against SHORTCUTS while the others had air around them.
     *
     * ⚠️ Nine tabs since 6.4.0: Decoder joined Video, by Marcello's choice on 01/10/2026 (option B
     * of the mockup). The reason was the bitrate: with PyroWave, HDR and 4:4:4 decide its default,
     * and they sat in another tab. Video is now three cards — Stream (what is sent, ending in the
     * bitrate those rows set), Display (how it is shown) and Decoder. The 09/09/2026 objection —
     * a merged tab is long to scroll — still holds for other joins: Network+Session would be a
     * tab of roughly 1700 lines, and seven long tabs are worse than ten short ones.
     *
     * The real cost was never the count, it was that the LB/RB ring did not wrap: About back
     * to Video was nine presses. That is fixed where it belonged, in Keys.onPressed above.
     */
    readonly property var _tabs: [
        { key: "video",       label: qsTr("Video")     },
        { key: "audio",       label: qsTr("Audio")     },
        { key: "input",       label: qsTr("Input")     },
        // Beside Input since 7.0.0 (09/10/2026): both are about the controls in your hands.
        { key: "shortcuts",   label: qsTr("Shortcuts") },
        { key: "network",     label: qsTr("Network")   },
        // "Session" until 13/10/2026: its host rows moved to Video and StreamTweak, and what is
        // left is the interface — so it is named for that.
        { key: "interface",   label: qsTr("Interface") },
        // 8.4.0 (31/10/2026): the LG TV follows this PC — variant B of docs/mockups/tv/, a tab of
        // its own rather than more rows in Interface.
        { key: "tv",          label: qsTr("TV")        },
        { key: "overlay",     label: qsTr("Overlay")   },
        { key: "about",       label: qsTr("About")     }
    ]
    function _ti(key) {
        for (var i = 0; i < _tabs.length; i++)
            if (_tabs[i].key === key) return i
        return -1
    }

    // For the capture tool only (S33, 04/12/2026): a tab by its key, without LB/RB, and the PyroWave
    // notice (a notice: Close writes nothing).
    function devTab(key) { tabBar.currentIndex = _ti(key) }
    function devPyroWaveNotice(unused) { pyroWaveNoticeDialog.open() }
    // S41: the two clear dialogs ("logs" / "covers"), closed with Esc by the capture script —
    // the focus starts on Cancel, and Clear is never pressed.
    function devClearDialog(kind) {
        if (kind === "covers") clearCoversDialog.open()
        else clearLogsDialog.open()
    }
    // S52: the page scrolled to its end, where the Overlay tab's preview is — the focus stays put.
    function devScrollEnd(unused) {
        contentFlick.contentY = Math.max(0, contentFlick.contentHeight - contentFlick.height)
    }
    // S39: the TV pairing popup drawn at one step ("search", "choose", "prompt", "none", "done",
    // "failed") — nothing is looked for or paired.
    function devTvPair(step) {
        tvPairDialog.devMode = step
        tvPairDialog.open()
    }
    // S38: the window-mode notice; closed with Esc by the capture script, never Restart.
    function devUiModeNotice(unused) { uiModeRestartDialog.open() }
    // S37: the two Tailscale notices ("restart" / "stop"). The restart one never restarts here:
    // its Restart is the only way to act, and a capture script never presses it.
    function devTailscaleNotice(kind) {
        if (kind === "stop") tailscaleStopNoticeDialog.open()
        else tailscaleRestartDialog.open()
    }
    // S36: the keyboard shortcut popup for the first action, nothing saved.
    function devKeyCapture(unused) {
        var rows = ShortcutManager.keyboardModel()
        if (rows.length === 0) return
        kbCaptureDialog.devOnly = true
        kbCaptureDialog.openFor(rows[0].action, rows[0].name)
    }
    // S35: the pad combo popup for the first action, nothing saved.
    function devPadCapture(unused) {
        var rows = ShortcutManager.gamepadModel()
        if (rows.length === 0) return
        padCaptureDialog.devOnly = true
        padCaptureDialog.openFor(rows[0].action, rows[0].name, rows[0].mask)
    }

    // The strip itself is SectionTabBar (6.0.0), shared with the host profile and per-game
    // dialogs so the three are one design. Settings leaves its LB/RB prompts off: the status
    // bar already carries them here.
    // ⚠️ 9.0.0 «A · Schede»: the pill of glass sits on the title's line, in the middle, between
    // "Settings" and the clock — no longer a strip under the title. It shrinks its tabs' padding
    // when the room between the two is short (SectionTabBar).
    SectionTabBar {
        id: tabBar
        anchors.verticalCenter: header.verticalCenter
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.max(settingsScreen._px(300), parent.width - 2 * settingsScreen._px(190))
        height: settingsScreen._px(48)
        u: settingsScreen._u
        tabs: settingsScreen._tabs
        onCurrentIndexChanged: { tabSlide.to(currentIndex); settingsScreen.focusFirstControl(currentIndex) }
    }

    // Green outline shown around the active control when it has focus.
    // Hidden in pointer mode so the keyboard/gamepad focus ring does not
    // linger on the last-focused control while the user is driving with
    // the mouse (would otherwise highlight two controls at once).
    // 25/11/2026: the neon tube every focus wears (FocusGlow), not a 3 px line of its own.
    // «experimental» beside a row's name (S33, 04/12/2026): a tag, not words in the name — the name is
    // the one the game's page and the profiles use.
    component ExperimentalTag: Rectangle {
        implicitWidth: tagText.implicitWidth + settingsScreen._px(12)
        implicitHeight: tagText.implicitHeight + settingsScreen._px(4)
        radius: settingsScreen._px(4)
        color: "transparent"
        border.width: 1
        border.color: Theme.lineHigh
        Label {
            id: tagText
            anchors.centerIn: parent
            text: qsTr("experimental")
            font.family: Theme.family
            font.pixelSize: Theme.pxCaption
            color: settingsScreen._textDim
        }
    }
    component FocusFrame: FocusGlow {
        property Item target
        radius: settingsScreen._px(6)
        visible: target && target.activeFocus && SdlGamepadKeyNavigation.inputMode !== "pointer"
        z: 1
    }

    // Notice placed at the top of any settings sub-block that contains rows locked
    // by the active host profile. Collapses to zero height when not active.
    // Sibling of ProfileLockNotice, same grammar: the rows below cannot act, and this says
    // why. A different glyph so the two reasons are never mistaken for each other — one is
    // "another layer owns this", the other is "the host cannot do it".
    component StreamTweakOffNotice: Item {
        property bool active: false
        width: parent ? parent.width : 0
        visible: active
        height: visible ? settingsScreen._rowHeight : 0
        Row {
            anchors.left: parent.left; anchors.leftMargin: settingsScreen._px(16)
            anchors.right: parent.right; anchors.rightMargin: settingsScreen._px(16)
            anchors.verticalCenter: parent.verticalCenter
            spacing: settingsScreen._px(8)
            Label {
                text: "🔌"; font.pixelSize: Theme.pxSmall
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: parent.width - settingsScreen._px(28)
                anchors.verticalCenter: parent.verticalCenter
                text: settingsScreen._stOffWhy
                font.family: Theme.family; font.pixelSize: Theme.pxSmall
                color: settingsScreen._textDim
                wrapMode: Text.WordWrap
            }
        }
    }

    component ProfileLockNotice: Item {
        property bool active: false
        width: parent ? parent.width : 0
        visible: active && settingsScreen.activeProfileName.length > 0
        height: visible ? settingsScreen._rowHeight : 0
        Row {
            anchors.left: parent.left; anchors.leftMargin: settingsScreen._px(16)
            anchors.right: parent.right; anchors.rightMargin: settingsScreen._px(16)
            anchors.verticalCenter: parent.verticalCenter
            spacing: settingsScreen._px(8)
            Label {
                text: "🔒"; font.pixelSize: Theme.pxSmall
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: parent.width - settingsScreen._px(28)
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Greyed settings are controlled by the active host profile “%1”.")
                      .arg(settingsScreen.activeProfileName)
                font.family: Theme.family; font.pixelSize: Theme.pxSmall
                color: settingsScreen._textDim
                wrapMode: Text.WordWrap
            }
        }
        RowSeparator {
            anchors.bottom: parent.bottom
        }
    }

    // The right stick scrolls this view (7.0.0) — see PadScroll.
    PadScroll { flick: contentFlick }
    TabSlide { id: tabSlide }
    // Room kept around the cards inside the view, for their shadows: the view clips, and a
    // card flush with its edge had its shadow cut straight at the sides (23/11/2026).
    readonly property int _shadowPad: _px(24)
    /*
     * How far the first card's glass reaches above the view's content (25/11/2026): the glass
     * grows up over its section title by SettingsCardGlass.titlePad, so the first card started
     * above the view and its top — the 8.8.4 hairline since that day — was cut by the clip. The
     * content goes down by this much inside the view, and the view up by as much, so nothing
     * moves on screen.
     */
    readonly property int _glassLift: Math.round(16 * Theme.uiScale)
    Flickable {
        id: contentFlick
        // 9.0.0 «A · Schede»: one column of cards as wide as the window allows, edge to edge with
        // the header's margins — Marcello, 23/11/2026, «colonna più larga»: the 900 px column in
        // the middle left the sides empty. The view reaches _shadowPad past the cards.
        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: settingsScreen._px(30) - settingsScreen._shadowPad
        anchors.rightMargin: settingsScreen._px(30) - settingsScreen._shadowPad
        anchors.topMargin: settingsScreen._px(22) - settingsScreen._glassLift
        anchors.bottomMargin: settingsScreen._px(20)

        boundsBehavior: Flickable.OvershootBounds
        clip: true
        contentWidth: width
        contentHeight: tabContent.implicitHeight + settingsScreen._shadowPad + settingsScreen._glassLift

        // LB/RB must reach the tab switcher even if focus is inside the Flickable.
        Keys.forwardTo: [settingsScreen]

        // Auto-scroll: keep the focused row in view as D-pad navigation moves
        // through the tab body. Otherwise focus would land on off-screen rows.
        // focus to rows that the user can't see until they mouse-scroll.
        property Item activeFocusItem: Window.activeFocusItem
        onActiveFocusItemChanged: {
            if (!activeFocusItem) return
            // Walk up to verify the focused item belongs to this Flickable.
            var p = activeFocusItem
            var inside = false
            while (p) {
                if (p === contentFlick) { inside = true; break }
                p = p.parent
            }
            if (!inside) return

            // Clear of the edge's fade (EdgeFade, 40 units) and a little more (S33, 04/12/2026): at 24 px
            // the focused row stopped half under the fade at the bottom of the page.
            var margin = settingsScreen._px(56)

            // A row may ask for its container to be revealed instead of itself — the overlay
            // preview does, because one of its lines on screen says nothing about the block.
            //
            // ⚠️ Only when the container fits the viewport. Without that check every keypress
            // inside a taller-than-the-screen block would scroll back to its top, making its
            // lower rows unreachable. Reading an undeclared property returns undefined here,
            // so rows that do not opt in need no changes.
            var target = activeFocusItem.revealTarget
            var ref = (target && target.height <= height - margin * 2)
                      ? target : activeFocusItem

            // In the view's content coordinates (tabContent sits _glassLift down in it).
            var pos    = ref.mapToItem(contentFlick.contentItem, 0, 0)
            var top    = pos.y
            var bottom = pos.y + ref.height

            if (top < contentY + margin) {
                // Near the start of the page, all the way up (25/11/2026): stopping 24 px above
                // the first row left the first card's top — its title and its hairline — out of
                // view, and it showed for a moment while scrolling up and went again.
                var y = top - margin
                contentY = y < settingsScreen._px(160) ? 0 : y
            } else if (bottom > contentY + height - margin) {
                contentY = Math.min(
                    Math.max(0, contentHeight - height),
                    bottom - height + margin
                )
            }
        }

        // The app's bar (8.3.0, #48): in the 16 px gutter tabContent leaves on the right, clear of
        // the cards — Material's grey one sat over their edge.
        ScrollBar.vertical: ThemedScrollBar { }

        Item {
            id: tabContent
            // The tab content slides in the direction of LB/RB (7.0.0).
            transform: tabSlide.shift
            opacity: tabSlide.opacity
            
            
            // Inside the view's shadow margin on both sides; the scroll bar runs in the right one.
            x: settingsScreen._shadowPad
            y: settingsScreen._glassLift
            width: contentFlick.width - 2 * settingsScreen._shadowPad

            // Use only the active tab's column height; childrenRect would
            // include invisible sibling tabs and oversize the scrollbar.
            implicitHeight: {
                var t = settingsScreen._tabs[tabBar.currentIndex]
                switch (t ? t.key : "") {
                    case "video":       return videoTab.implicitHeight
                    case "audio":       return audioTab.implicitHeight
                    case "input":       return inputTab.implicitHeight
                    case "network":     return networkTab.implicitHeight
                    case "interface":   return interfaceTab.implicitHeight
                    case "tv":          return tvTab.implicitHeight
                    case "overlay":     return overlayTab.implicitHeight
                    case "shortcuts":   return shortcutsTab.implicitHeight
                    case "about":       return aboutTab.implicitHeight
                }
                return 0
            }

            // ──────────────────────────────────────────────────────────────────
            //                              VIDEO TAB
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: videoTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("video")
                spacing: settingsScreen._px(16)

                // ── Section: STREAM ──────────────────────────────────────
                Label {
                    text: qsTr("Stream")
                    // S33 (G5 D6): in sentence case, told apart by text3 and the weight; named so
                    // SettingsCardGlass takes it in. 10 shorter: the band above the first row.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: streamCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: streamCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // One notice per card, not per row: every lockable row in this card
                        // reports here, and the Display card below has its own.
                        ProfileLockNotice {
                            active: settingsScreen._lockRes
                                    || settingsScreen._lockFps
                                    || settingsScreen._lockCodec
                                    || settingsScreen._lockHdr
                                    || settingsScreen._lockYuv444
                                    || settingsScreen._lockBitrate
                        }

                        /*
                         * ── Resolution ────────────────────────────────────────
                         *
                         * One row per setting since 5.5.0. They shared one row while both
                         * strips were four fixed pills wide; with the display's own values
                         * in them and a Custom pill after each, the pair no longer fits the
                         * 1280 minimum window — and they were always two settings.
                         */
                        Item {
                            width: parent.width
                            height: resolutionHint.text.length > 0 ? settingsScreen._rowHeightTall
                                                                   : settingsScreen._rowHeight

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Resolution")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                // Says what the dotted pill is, without a legend: the value
                                // itself, which is the only thing the user can act on.
                                Label {
                                    id: resolutionHint
                                    text: settingsScreen._displayHint(settingsScreen._video.resHint)
                                    visible: text.length > 0
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            Row {
                                id: resRow
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(12)

                                SegmentedSelector {
                                    id: resolutionSelector
                                    anchors.verticalCenter: parent.verticalCenter
                                    enabled: !settingsScreen._lockRes
                                    opacity: enabled ? 1.0 : 0.4

                                    // Presets plus this machine's own panels — one table,
                                    // built in C++, shared with the two override dialogs.
                                    readonly property var _entries: settingsScreen._video.res

                                    // S33 (04/12/2026, variant B): Custom is the strip's last entry, as on
                                    // the game's page and the profiles — it was a pill of its own beside it.
                                    // Chosen when no entry matches, and then it names the value.
                                    property bool _isCustom: false
                                    labels: _entries.map(function(e) { return e.label })
                                            .concat([_isCustom ? StreamingPreferences.width + "×" + StreamingPreferences.height
                                                               : qsTr("Custom")])
                                    nativeIndices: {
                                        var out = []
                                        for (var i = 0; i < _entries.length; i++)
                                            if (_entries[i].isNative) out.push(i)
                                        return out
                                    }

                                    // The matching entry, or Custom when the resolution is not one of them.
                                    function _resync() {
                                        for (var i = 0; i < _entries.length; i++) {
                                            if (_entries[i].width === StreamingPreferences.width
                                             && _entries[i].height === StreamingPreferences.height) {
                                                _isCustom = false
                                                currentIndex = i
                                                return
                                            }
                                        }
                                        _isCustom = true
                                        currentIndex = _entries.length
                                    }
                                    // The selector moved to Custom by itself: back to the truth once
                                    // the dialog is gone, applied or not.
                                    Connections {
                                        target: customResDialog
                                        function onClosed() { resolutionSelector._resync() }
                                    }

                                    Component.onCompleted: _resync()

                                    // width/height share the displayModeChanged NOTIFY signal.
                                    Connections {
                                        target: StreamingPreferences
                                        function onDisplayModeChanged() { resolutionSelector._resync() }
                                    }

                                    onActivated: function(idx) {
                                        if (idx >= _entries.length) {
                                            customResDialog.initWidth  = StreamingPreferences.width
                                            customResDialog.initHeight = StreamingPreferences.height
                                            customResDialog.open()
                                            return
                                        }
                                        var w = _entries[idx].width, h = _entries[idx].height
                                        if (StreamingPreferences.width !== w || StreamingPreferences.height !== h) {
                                            StreamingPreferences.width  = w
                                            StreamingPreferences.height = h
                                            if (StreamingPreferences.autoAdjustBitrate) {
                                                StreamingPreferences.bitrateKbps = settingsScreen._defaultBitrate(
                                                    w, h, StreamingPreferences.fps)
                                                bitrateSlider.value = StreamingPreferences.bitrateKbps
                                            }
                                            StreamingPreferences.save()
                                        }
                                    }

                                }
                            }
                        }
                        RowSeparator { }

                        // ── Frame rate ────────────────────────────────────────
                        Item {
                            width: parent.width
                            height: fpsHint.text.length > 0 ? settingsScreen._rowHeightTall
                                                            : settingsScreen._rowHeight

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Frame rate")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    // 7.0.0: the VRR rate is new on this row.
                                    NewBadge { since: "7.0.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    id: fpsHint
                                    text: {
                                        var base = settingsScreen._displayHint(settingsScreen._video.fpsHint)
                                        // VRR (§73.4.1): the recommendation rides the existing caption
                                        // instead of adding pills, so the strip never reorders itself
                                        // when a switch is flipped.
                                        if (StreamingPreferences.enableVrr && settingsScreen._vrrRec.fps) {
                                            var rec = qsTr("VRR: %1 FPS recommended").arg(settingsScreen._vrrRec.fps)
                                            return base.length > 0 ? base + " · " + rec : rec
                                        }
                                        return base
                                    }
                                    visible: text.length > 0
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            Row {
                                id: fpsRow
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(12)

                                SegmentedSelector {
                                    id: fpsSelector
                                    anchors.verticalCenter: parent.verticalCenter
                                    enabled: !settingsScreen._lockFps
                                    opacity: enabled ? 1.0 : 0.4

                                    /*
                                     * The display's rates, and — while VRR is on — the rate
                                     * recommended for VRR as the last pill, "116 VRR" (7.0.0).
                                     * In the strip, not beside it (09/10/2026): as a pill of its
                                     * own it was one more pad stop than any other row had, and its
                                     * outline read as a focus ring that never left it. Not added
                                     * when it equals one of the rates already listed.
                                     */
                                    readonly property var _entries: {
                                        var e = settingsScreen._video.fps.slice()
                                        var rec = settingsScreen._vrrRec.fps || 0
                                        if (StreamingPreferences.enableVrr && rec > 0
                                                && !e.some(function(x) { return x.value === rec }))
                                            e.push({ label: qsTr("%1 VRR").arg(rec), value: rec, isNative: false })
                                        return e
                                    }
                                    on_EntriesChanged: _resync()

                                    // Custom last, in the strip (S33), naming the value when it is one.
                                    property bool _isCustom: false
                                    labels: _entries.map(function(e) { return e.label })
                                            .concat([_isCustom ? String(StreamingPreferences.fps) : qsTr("Custom")])
                                    nativeIndices: {
                                        var out = []
                                        for (var i = 0; i < _entries.length; i++)
                                            if (_entries[i].isNative) out.push(i)
                                        return out
                                    }

                                    /*
                                     * ⚠️ There used to be a second path here: a value that was
                                     * not one of the four presets was prepended to the strip as
                                     * an extra pill. That is what displayed the 165 this row
                                     * could not otherwise produce — a value that had arrived
                                     * from Moonlight's settings store, back when we shared it.
                                     * It is gone: an off-list value now lives on the Custom
                                     * pill, exactly as the resolution row has always done it.
                                     */
                                    function _resync() {
                                        for (var i = 0; i < _entries.length; i++) {
                                            if (_entries[i].value === StreamingPreferences.fps) {
                                                _isCustom = false
                                                currentIndex = i
                                                return
                                            }
                                        }
                                        _isCustom = true
                                        currentIndex = _entries.length
                                    }
                                    Connections {
                                        target: customFpsDialog
                                        function onClosed() { fpsSelector._resync() }
                                    }

                                    Component.onCompleted: _resync()

                                    Connections {
                                        target: StreamingPreferences
                                        function onFpsChanged() { fpsSelector._resync() }
                                    }

                                    onActivated: function(idx) {
                                        if (idx >= _entries.length) {
                                            customFpsDialog.initFps = StreamingPreferences.fps
                                            customFpsDialog.open()
                                            return
                                        }
                                        var f = _entries[idx].value
                                        if (StreamingPreferences.fps !== f) {
                                            StreamingPreferences.fps = f
                                            if (StreamingPreferences.autoAdjustBitrate) {
                                                StreamingPreferences.bitrateKbps = settingsScreen._defaultBitrate(
                                                    StreamingPreferences.width, StreamingPreferences.height, f)
                                                bitrateSlider.value = StreamingPreferences.bitrateKbps
                                            }
                                            StreamingPreferences.save()
                                        }
                                    }

                                }
                            }
                        }
                        RowSeparator { }

                        // ── Video codec ───────────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight
                            enabled: !settingsScreen._lockCodec
                            opacity: enabled ? 1.0 : 0.4

                            Label {
                                text: qsTr("Video codec")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            SegmentedSelector {
                                id: codecSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                // PyroWave (6.4.0) only where this build can decode it.
                                labels: SystemProperties.hasPyroWave
                                        ? [qsTr("Auto"), qsTr("H.264"), qsTr("HEVC"), qsTr("AV1"), qsTr("PyroWave")]
                                        : [qsTr("Auto"), qsTr("H.264"), qsTr("HEVC"), qsTr("AV1")]
                                property var _values: SystemProperties.hasPyroWave
                                        ? [StreamingPreferences.VCC_AUTO,
                                           StreamingPreferences.VCC_FORCE_H264,
                                           StreamingPreferences.VCC_FORCE_HEVC,
                                           StreamingPreferences.VCC_FORCE_AV1,
                                           StreamingPreferences.VCC_FORCE_PYROWAVE]
                                        : [StreamingPreferences.VCC_AUTO,
                                           StreamingPreferences.VCC_FORCE_H264,
                                           StreamingPreferences.VCC_FORCE_HEVC,
                                           StreamingPreferences.VCC_FORCE_AV1]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.videoCodecConfig
                                        for (var i = 0; i < codecSelector._values.length; i++) {
                                            if (codecSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                onActivated: function(idx) {
                                    var wasPyroWave = StreamingPreferences.videoCodecConfig === StreamingPreferences.VCC_FORCE_PYROWAVE
                                    StreamingPreferences.videoCodecConfig = _values[idx]
                                    // As in Nonary's vrr18: crossing in or out of PyroWave swaps
                                    // the default when the bitrate was never touched, and a
                                    // bitrate above the new ceiling comes down to it.
                                    var isPyroWave = _values[idx] === StreamingPreferences.VCC_FORCE_PYROWAVE
                                    var maxKbps = StreamingPreferences.getMaxBitrate(_values[idx])
                                    if (isPyroWave !== wasPyroWave && StreamingPreferences.autoAdjustBitrate) {
                                        StreamingPreferences.bitrateKbps = settingsScreen._defaultBitrate(
                                            StreamingPreferences.width, StreamingPreferences.height,
                                            StreamingPreferences.fps)
                                        bitrateSlider.value = StreamingPreferences.bitrateKbps
                                    }
                                    else if (StreamingPreferences.bitrateKbps > maxKbps) {
                                        StreamingPreferences.bitrateKbps = maxKbps
                                        bitrateSlider.value = maxKbps
                                    }
                                    StreamingPreferences.save()
                                    // Said once, when it is picked: PyroWave only pays off on a
                                    // wired link with bandwidth to spare, and a bitrate left at
                                    // the other codecs' level makes it look worse than they do.
                                    if (!wasPyroWave && _values[idx] === StreamingPreferences.VCC_FORCE_PYROWAVE) {
                                        pyroWaveNoticeDialog.open()
                                    }
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Enable HDR ────────────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall
                            enabled: !settingsScreen._lockHdr
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("HDR")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Some games need an HDR monitor on the host")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: hdrSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.enableHdr
                                onToggled: function(v) {
                                    StreamingPreferences.enableHdr = v
                                    // PyroWave's default allows for HDR; the other codecs' does not.
                                    if (settingsScreen._pyroWave && StreamingPreferences.autoAdjustBitrate) {
                                        StreamingPreferences.bitrateKbps = settingsScreen._defaultBitrate(
                                            StreamingPreferences.width, StreamingPreferences.height,
                                            StreamingPreferences.fps)
                                        bitrateSlider.value = StreamingPreferences.bitrateKbps
                                    }
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Enable YUV 4:4:4 ──────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall
                            enabled: !settingsScreen._lockYuv444
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                // S33: the name as on the game's page and the profiles, «experimental» as a tag.
                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("YUV 4:4:4")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    ExperimentalTag { anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    text: qsTr("Sharper text, for the desktop and slow games")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: yuv444Switch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.enableYUV444
                                onToggled: function(v) {
                                    StreamingPreferences.enableYUV444 = v
                                    if (StreamingPreferences.autoAdjustBitrate) {
                                        StreamingPreferences.bitrateKbps = settingsScreen._defaultBitrate(
                                            StreamingPreferences.width, StreamingPreferences.height,
                                            StreamingPreferences.fps)
                                        bitrateSlider.value = StreamingPreferences.bitrateKbps
                                    }
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Video bitrate ─────────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall
                            enabled: !settingsScreen._lockBitrate
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Bitrate")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    // The warning that lived on Unlock bitrate limit until 6.4.0.
                                    text: settingsScreen._pyroWave
                                          ? qsTr("PyroWave: wired network, hundreds of Mbps")
                                          : qsTr("Above 150 Mbps: wired network only")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            FocusFrame { anchors.fill: bitrateSlider; anchors.margins: -6; target: bitrateSlider }

                            // Bridges current vs recommended → AppShell status-bar X·Default hint.
                            Binding {
                                target: settingsScreen
                                property: "bitrateNonDefault"
                                value: StreamingPreferences.bitrateKbps !== settingsScreen._defaultBitrate(
                                            StreamingPreferences.width, StreamingPreferences.height,
                                            StreamingPreferences.fps)
                            }

                            ThemedSlider {
                                id: bitrateSlider
                                anchors.right: bitrateValueLabel.left
                                anchors.rightMargin: settingsScreen._px(12)
                                anchors.verticalCenter: parent.verticalCenter
                                width: settingsScreen._px(240)

                                // A lower ceiling (leaving PyroWave) clamps `value`, and
                                // onValueChanged writes the clamped figure back.
                                from: settingsScreen._pyroWave ? 5000 : 500
                                to: StreamingPreferences.getMaxBitrate(StreamingPreferences.videoCodecConfig)
                                stepSize: settingsScreen._pyroWave ? 5000 : 500
                                snapMode: Slider.SnapAlways
                                value: StreamingPreferences.bitrateKbps

                                onValueChanged: {
                                    // Equal on the binding's first evaluation, so opening the page
                                    // writes nothing.
                                    if (StreamingPreferences.bitrateKbps !== value) {
                                        StreamingPreferences.bitrateKbps = value
                                        bitrateSaveTimer.restart()
                                    }
                                }
                                onMoved:        { StreamingPreferences.autoAdjustBitrate = false }

                                // A slider reports every step of a drag, so saving on each one
                                // would write the whole preference set dozens of times to cross
                                // the track. The write waits for the movement to stop instead.
                                //
                                // ⚠️ It has to hang off valueChanged and not moved(): the
                                // keyboard/pad path below sets `value` directly, and moved() only
                                // fires for mouse, wheel and the control's own key handling.
                                Timer {
                                    id: bitrateSaveTimer
                                    interval: 600
                                    onTriggered: StreamingPreferences.save()
                                }

                                // Hold-to-accelerate on ◀/▶: tap = ±0.5 Mbps, hold ramps 1×→20×.
                                property int  _accelDir: 0       // -1 / 0 / +1
                                property int  _accelTicks: 0

                                Timer {
                                    id: bitrateAccelTimer
                                    interval: 60
                                    repeat: true
                                    onTriggered: {
                                        if (bitrateSlider._accelDir === 0) { stop(); return }
                                        bitrateSlider._accelTicks++
                                        var mult = Math.min(20, 1 + Math.floor(bitrateSlider._accelTicks / 4))
                                        var delta = bitrateSlider._accelDir * bitrateSlider.stepSize * mult
                                        var v = Math.max(bitrateSlider.from,
                                                Math.min(bitrateSlider.to, bitrateSlider.value + delta))
                                        if (v !== bitrateSlider.value) {
                                            bitrateSlider.value = v
                                            StreamingPreferences.autoAdjustBitrate = false
                                        }
                                    }
                                }

                                function _startAccel(dir) {
                                    var v = Math.max(from, Math.min(to, value + dir * stepSize))
                                    if (v !== value) { value = v; StreamingPreferences.autoAdjustBitrate = false }
                                    _accelDir   = dir
                                    _accelTicks = 0
                                    bitrateAccelTimer.start()
                                }
                                function _stopAccel() {
                                    _accelDir = 0
                                    _accelTicks = 0
                                    bitrateAccelTimer.stop()
                                }

                                Keys.onPressed: function(event) {
                                    if (event.isAutoRepeat) { event.accepted = true; return }
                                    if (event.key === Qt.Key_Left)  { _startAccel(-1); event.accepted = true }
                                    if (event.key === Qt.Key_Right) { _startAccel(+1); event.accepted = true }
                                }
                                Keys.onReleased: function(event) {
                                    if (event.isAutoRepeat) { event.accepted = true; return }
                                    if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                                        _stopAccel()
                                        event.accepted = true
                                    }
                                }
                            }

                            Label {
                                id: bitrateValueLabel
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                text: (StreamingPreferences.bitrateKbps / 1000).toFixed(0) + " Mbps"
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall
                                font.bold: true
                                color: Theme.inkText
                                horizontalAlignment: Text.AlignRight
                                width: settingsScreen._px(80)
                            }
                        }
                    }
                }

                // ── Section: DISPLAY ─────────────────────────────────────
                Label {
                    text: qsTr("Display")
                    // S33 (G5 D6): in sentence case, told apart by text3 and the weight; named so
                    // SettingsCardGlass takes it in. 10 shorter: the band above the first row.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: displayCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: displayCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        ProfileLockNotice {
                            active: settingsScreen._lockDisplayMode
                                    || settingsScreen._lockVsync
                                    || settingsScreen._lockFramePacing
                        }

                        // ── Display mode ──────────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall
                            enabled: !settingsScreen._lockDisplayMode && !settingsScreen._vrrActive
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Display mode")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: settingsScreen._vrrActive ? qsTr("Borderless with VRR")
                                                                    : qsTr("Fullscreen is fastest · Borderless allows Alt+Tab and overlays")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: displayModeSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Fullscreen"), qsTr("Borderless"), qsTr("Windowed")]
                                property var _values: [
                                    StreamingPreferences.WM_FULLSCREEN,
                                    StreamingPreferences.WM_FULLSCREEN_DESKTOP,
                                    StreamingPreferences.WM_WINDOWED
                                ]

                                // Reactive: re-evaluates whenever the underlying preference
                                // changes (here or elsewhere), keeping the highlighted pill
                                // in sync without an explicit setter call.
                                Binding on currentIndex {
                                    value: {
                                        var v = settingsScreen._vrrActive ? StreamingPreferences.WM_FULLSCREEN_DESKTOP : StreamingPreferences.windowMode
                                        for (var i = 0; i < displayModeSelector._values.length; i++) {
                                            if (displayModeSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                onActivated: function(idx) { StreamingPreferences.windowMode = _values[idx]; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── V-Sync ────────────────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall
                            enabled: !settingsScreen._lockVsync && !settingsScreen._vrrActive
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("V-Sync")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: settingsScreen._vrrActive ? qsTr("On with VRR") : qsTr("Off lowers latency but can tear")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: vsyncSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.enableVsync
                                // ⚠️ No guard, and there used to be one on every row here. The
                                // switches signalled on `checked` changing, which included the
                                // binding's first evaluation, so an unguarded save() wrote the
                                // whole preference set once per switch every time this page
                                // opened. `onToggled` fires only on a click or the d-pad — see
                                // the note in OnOffSelector. Every row below follows this shape.
                                onToggled: function(v) { StreamingPreferences.enableVsync = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Frame Pacing ──────────────────────────────────────
                        Item {
                            id: fpRow
                            width: parent.width
                            height: Math.max(settingsScreen._rowHeightTall, fpCol.implicitHeight + settingsScreen._px(16))
                            // Frame pacing has no effect without V-Sync: Session passes
                            // FP_OFF to the decoder whenever V-Sync is disabled, and the
                            // software Pacer is gated on it. Lock the control instead of
                            // letting it show a value that is silently ignored. The stored
                            // mode is deliberately left untouched, so re-enabling V-Sync
                            // restores the choice.
                            enabled: !settingsScreen._lockFramePacing
                                     && StreamingPreferences.enableVsync
                                     && !settingsScreen._vrrActive
                            opacity: enabled ? 1.0 : 0.4

                            // ⚠️ The conditional 2:2 warning that stood here went with the
                            // hardware cadence in 5.2.0. It told the user their settings had
                            // landed on the arrangement behind issue #9 and pointed at Match
                            // frame rate as the way out; neither the arrangement nor that
                            // setting exists any more, so the warning would have nothing to
                            // warn about and nowhere to send anyone.

                            Column {
                                id: fpCol
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: framePacingSelector.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Frame pacing")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: settingsScreen._vrrActive ? qsTr("On with VRR")
                                          : StreamingPreferences.enableVsync
                                          ? qsTr("Even frame timing, no judder on high-refresh displays")
                                          : qsTr("Needs V-Sync")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: framePacingSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Off"), qsTr("On")]
                                property var _values: [
                                    StreamingPreferences.FP_OFF,
                                    StreamingPreferences.FP_ON
                                ]

                                Binding on currentIndex {
                                    value: {
                                        // With V-Sync off nothing is pacing, so show Off (index 0)
                                        // rather than the saved mode: the user reads the selector as
                                        // "what is happening", and a greyed "Automatic" just invites
                                        // the question "why isn't it?".
                                        //
                                        // This changes the display ONLY — the stored preference is
                                        // untouched and reappears here as soon as V-Sync is back on.
                                        // Safe because onActivated fires on user interaction, not on
                                        // this binding, and the row is disabled in that state.
                                        if (!StreamingPreferences.enableVsync) return 0
                                        // VRR: pacing is on whatever is saved — the VRR worker paces, and
                                        // a refused VRR falls back with pacing forced on.
                                        if (settingsScreen._vrrActive) return 1
                                        var v = StreamingPreferences.framePacingMode
                                        for (var i = 0; i < framePacingSelector._values.length; i++) {
                                            if (framePacingSelector._values[i] === v) return i
                                        }
                                        return 0
                                    }
                                }
                                onActivated: function(idx) { StreamingPreferences.framePacingMode = _values[idx]; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Fractional V-Sync (5.6.0 experiment) ──────────────
                        //
                        // ⚠️ Experimental, off by default, and it needs BOTH V-Sync and
                        // Frame Pacing: without the Pacer this is the 5.1.x arrangement
                        // that produced issue #9, so the row locks rather than letting
                        // the pair be reached. The renderer gates on the same two again.
                        Item {
                            id: fracVsyncRow
                            width: parent.width
                            height: Math.max(settingsScreen._rowHeightTall, fracVsyncCol.implicitHeight + settingsScreen._px(16))
                            enabled: StreamingPreferences.enableVsync
                                     && StreamingPreferences.framePacingMode !== StreamingPreferences.FP_OFF
                                     // VRR (6.0.0) wins over this row: the two are mutually exclusive
                                     // and Session resolves them there, in one place (§73.11).
                                     && !settingsScreen._vrrActive
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                id: fracVsyncCol
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: fracVsyncSwitch.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                // S33: the name as on the game's page and the profiles, «experimental» as a tag.
                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Fractional V-Sync")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    ExperimentalTag { anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: fracVsyncRow.enabled
                                          // ⚠️ The condition is the ratio between the two, not the
                                          // screen on its own. Said as "144 Hz does not work" it
                                          // reads as a blacklist of panels, and @Soladus pointed
                                          // out that it is nothing of the kind: 144 Hz at 72 FPS
                                          // is a clean 2x. Naming the frame rate as the thing to
                                          // move is also the actionable half — the screen is not
                                          // something the user can change from here, and the
                                          // Custom pill on the row above is.
                                          ? qsTr("Each frame held for whole refreshes · the screen at an exact multiple of the frame rate (144 Hz: 72 FPS)")
                                          : settingsScreen._vrrActive
                                            ? qsTr("Off with VRR")
                                            : (!StreamingPreferences.enableVsync ? qsTr("Needs V-Sync") : qsTr("Needs Frame pacing"))
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: fracVsyncSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.fractionalVsync && !settingsScreen._vrrActive
                                onToggled: function(v) { StreamingPreferences.fractionalVsync = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── VRR (6.0.0) ───────────────────────────────────────────
                        //
                        // The pacing mode imported from Nonary/moonlight-qt (§73). A
                        // dependent of V-Sync, like Fractional V-Sync above, and mutually
                        // exclusive with it: Session resolves the pair once, VRR wins, and
                        // the Fractional row greys out saying so. The stored values are
                        // kept either way — a greyed row does not rewrite a preference.
                        Item {
                            id: vrrRow
                            width: parent.width
                            height: Math.max(settingsScreen._rowHeightTall, vrrCol.implicitHeight + settingsScreen._px(16))
                            enabled: StreamingPreferences.enableVsync
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                id: vrrCol
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: vrrSwitch.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                // S33: the name as on the game's page and the profiles, «experimental» as a tag.
                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("VRR")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    ExperimentalTag { anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: vrrRow.enabled
                                          ? ((StreamingPreferences.enableVrr && settingsScreen._vrrOverRate)
                                             ? qsTr("Inactive at %1 FPS on this %2 Hz display").arg(StreamingPreferences.fps).arg(settingsScreen._vrrRec.refreshHz)
                                             : qsTr("Each frame shown as soon as it is ready, for variable-refresh displays"))
                                          : qsTr("Needs V-Sync")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: vrrSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.enableVrr
                                onToggled: function(v) { StreamingPreferences.enableVrr = v; settingsScreen._applyVrrRate(v); StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── VRR timing ──────────────────────────────────────────
                        // Nonary's three controller profiles. The stored integers are also
                        // the controller's profile IDs, so the pills map through _values and
                        // never through the index itself.
                        Item {
                            id: vrrTimingRow
                            width: parent.width
                            height: settingsScreen._rowHeightTall
                            enabled: StreamingPreferences.enableVsync && StreamingPreferences.enableVrr
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: vrrTimingSelector.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("VRR timing")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: vrrTimingRow.enabled ? qsTr("Latency against smoothness · from the next stream")
                                                               : qsTr("Needs VRR")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: vrrTimingSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Low latency"), qsTr("Balanced"), qsTr("Smooth")]
                                property var _values: [
                                    StreamingPreferences.VLM_LOWEST_LATENCY,
                                    StreamingPreferences.VLM_BALANCED,
                                    StreamingPreferences.VLM_SMOOTHEST
                                ]

                                // Binding on, not a plain binding: SegmentedSelector writes
                                // currentIndex imperatively on a click (§64).
                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.vrrLatencyMode
                                        for (var i = 0; i < vrrTimingSelector._values.length; i++) {
                                            if (vrrTimingSelector._values[i] === v) return i
                                        }
                                        return 1
                                    }
                                }
                                onActivated: function(idx) { StreamingPreferences.vrrLatencyMode = _values[idx]; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Reduce judder ───────────────────────────────────────
                        Item {
                            id: vrrJudderRow
                            width: parent.width
                            height: Math.max(settingsScreen._rowHeightTall, vrrJudderCol.implicitHeight + settingsScreen._px(16))
                            enabled: StreamingPreferences.enableVsync && StreamingPreferences.enableVrr
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                id: vrrJudderCol
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: vrrJudderSwitch.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Reduce judder")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: vrrJudderRow.enabled ? qsTr("Evens out frame timing with the buffer VRR keeps")
                                                               : qsTr("Needs VRR")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: vrrJudderSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.smoothVrrFrameTiming
                                onToggled: function(v) { StreamingPreferences.smoothVrrFrameTiming = v; StreamingPreferences.save() }
                            }
                        }
                    }
                }

                // ── Section: DECODER ─────────────────────────────────────
                Label {
                    text: qsTr("Decoder")
                    // S33 (G5 D6): in sentence case, told apart by text3 and the weight; named so
                    // SettingsCardGlass takes it in. 10 shorter: the band above the first row.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: decoderCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: decoderCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Video decoder ─────────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Video decoder")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            SegmentedSelector {
                                id: decoderSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Auto"), qsTr("Software"), qsTr("Hardware")]
                                property var _values: [
                                    StreamingPreferences.VDS_AUTO,
                                    StreamingPreferences.VDS_FORCE_SOFTWARE,
                                    StreamingPreferences.VDS_FORCE_HARDWARE
                                ]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.videoDecoderSelection
                                        for (var i = 0; i < decoderSelector._values.length; i++) {
                                            if (decoderSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                onActivated: function(idx) { StreamingPreferences.videoDecoderSelection = _values[idx]; StreamingPreferences.save() }
                            }
                        }
                    }
                }

                // ── WHILE STREAMING (13/10/2026) ──────────────────────────────
                // What happens around a stream, on the host and on this device: the host rows
                // that were Session → Host, and Keep display awake and Discord, which
                // were under Interface without being interface. "Wait for the game to appear"
                // went to the StreamTweak tab instead (Launch): it needs StreamTweak.
                Label {
                    text: qsTr("While streaming")
                    // S33 (G5 D6): in sentence case, told apart by text3 and the weight; named so
                    // SettingsCardGlass takes it in. 10 shorter: the band above the first row.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: whileStreamingCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: whileStreamingCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Optimize game settings for streaming ──────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Optimize game settings for streaming")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: gameOptSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.gameOptimizations
                                onToggled: function(v) { StreamingPreferences.gameOptimizations = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Quit app when the stream window closes ────────────
                        // Not every way out any more: Quit session and Pause session say for
                        // themselves (Session::requestEnd). What is left is closing the window,
                        // cancelling a launch from the curtain, and a stop asked from outside.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Quit app when the stream window closes")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Also when a launch is cancelled · Quit session always closes the game, Pause session never does")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: quitAppSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.quitAppAfter
                                onToggled: function(v) { StreamingPreferences.quitAppAfter = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Keep display awake while streaming ────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Keep display awake while streaming")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("No screensaver or display sleep while streaming")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: keepAwakeSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.keepAwake
                                onToggled: function(v) { StreamingPreferences.keepAwake = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Discord Rich Presence ─────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Discord Rich Presence")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Shows the streamed game in your Discord status")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: discordSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.richPresence
                                onToggled: function(v) { StreamingPreferences.richPresence = v; StreamingPreferences.save() }
                            }
                        }
                    }
                }
            }

            // ──────────────────────────────────────────────────────────────────
            //                              AUDIO TAB
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: audioTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("audio")
                spacing: settingsScreen._px(16)

                // S34 (04/12/2026, Marcello): one card and no title — «Audio» only repeated the tab.
                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: audioCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: audioCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        ProfileLockNotice { active: settingsScreen._lockAudio }

                        // ── Channels (S34: «Audio configuration», named as on the game's page and the profiles) ──
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight
                            enabled: !settingsScreen._lockAudio
                            opacity: enabled ? 1.0 : 0.4

                            Label {
                                text: qsTr("Channels")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            SegmentedSelector {
                                id: audioConfigSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Stereo"), qsTr("5.1"), qsTr("7.1")]
                                property var _values: [
                                    StreamingPreferences.AC_STEREO,
                                    StreamingPreferences.AC_51_SURROUND,
                                    StreamingPreferences.AC_71_SURROUND
                                ]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.audioConfig
                                        for (var i = 0; i < audioConfigSelector._values.length; i++) {
                                            if (audioConfigSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                onActivated: function(idx) { StreamingPreferences.audioConfig = _values[idx]; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Mute host PC speakers ─────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Mute the host's speakers while streaming")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Restart a running game to apply it")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: muteHostSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: !StreamingPreferences.playAudioOnHost
                                // Inverted switch: the stored value is the opposite of the checkbox,
                                // so the guard has to compare against that, not against `checked`.
                                onToggled: function(v) { StreamingPreferences.playAudioOnHost = !v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Mute when window not focused ──────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            // S34: the name says it, the line under it said it again.
                            Label {
                                text: qsTr("Mute when the window is in the background")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: muteFocusSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.muteOnFocusLoss
                                onToggled: function(v) { StreamingPreferences.muteOnFocusLoss = v; StreamingPreferences.save() }
                            }
                        }
                    }
                }
            }

            // ──────────────────────────────────────────────────────────────────
            //                              INPUT TAB
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: inputTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("input")
                spacing: settingsScreen._px(16)

                // ── GAMEPAD section ───────────────────────────────────────────
                Label {
                    text: qsTr("Controller")
                    // S35 (G5 D6): in sentence case, as Video's (S33); named so SettingsCardGlass
                    // takes it in. 10 shorter: the band above the first row.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: gpCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: gpCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Swap A/B and X/Y controller buttons")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Nintendo-style layout")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: swapFaceSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.swapFaceButtons
                                onToggled: function(v) { StreamingPreferences.swapFaceButtons = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Force controller #1 always connected")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("A virtual pad stays on the host · for games without hot-plug")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: singleCtrlSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: !StreamingPreferences.multiController
                                onToggled: function(v) { StreamingPreferences.multiController = !v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Mouse control with controller (Start)")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: gamepadMouseSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.gamepadMouse
                                onToggled: function(v) { StreamingPreferences.gamepadMouse = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Process controller input in background")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Also when the window is not in focus")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: bgGamepadSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.backgroundGamepad
                                onToggled: function(v) { StreamingPreferences.backgroundGamepad = v; StreamingPreferences.save() }
                            }
                        }
                    }
                }

                // ── MOUSE & KEYBOARD section ──────────────────────────────────
                Label {
                    text: qsTr("Mouse & keyboard")
                    // S35 (G5 D6): in sentence case, as Video's (S33); named so SettingsCardGlass
                    // takes it in. 10 shorter: the band above the first row.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: mkCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: mkCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Optimize mouse for remote desktop ─────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Optimize mouse for remote desktop")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Cursor without capture · Ctrl+Alt+Shift+M")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: absMouseSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.absoluteMouseMode
                                onToggled: function(v) { StreamingPreferences.absoluteMouseMode = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Swap mouse buttons ────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Swap left and right mouse buttons")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: swapMouseSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.swapMouseButtons
                                onToggled: function(v) { StreamingPreferences.swapMouseButtons = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Reverse scroll direction ──────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Reverse scroll direction")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: revScrollSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.reverseScrollDirection
                                onToggled: function(v) { StreamingPreferences.reverseScrollDirection = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Use touchscreen as virtual trackpad ───────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Use touchscreen as virtual trackpad")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    // 8.3.0 (#48): Off passes touch and pen to the host as they are
                                    // (abstouch.cpp, LI_FF_PEN_TOUCH_EVENTS); the old text only said
                                    // "controls the pointer", the fallback for hosts without it.
                                    text: qsTr("Off: touch and pen reach the host as they are")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: touchSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: !StreamingPreferences.absoluteTouchMode
                                onToggled: function(v) { StreamingPreferences.absoluteTouchMode = !v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Capture system keyboard shortcuts ─────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Capture system keyboard shortcuts")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Alt+Tab and the like · never Ctrl+Alt+Del")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: captureSysKeysSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Never"), qsTr("In game"), qsTr("Always")]
                                property var _values: [
                                    StreamingPreferences.CSK_OFF,
                                    StreamingPreferences.CSK_FULLSCREEN,
                                    StreamingPreferences.CSK_ALWAYS
                                ]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.captureSysKeysMode
                                        for (var i = 0; i < captureSysKeysSelector._values.length; i++) {
                                            if (captureSysKeysSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                onActivated: function(idx) { StreamingPreferences.captureSysKeysMode = _values[idx]; StreamingPreferences.save() }
                            }
                        }
                    }
                }
            }

            // ──────────────────────────────────────────────────────────────────
            //                            NETWORK TAB
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: networkTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("network")
                spacing: settingsScreen._px(16)

                // S37 (08/12/2026): no title on the first card — «Network» only repeated the tab (as Audio, S34).

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: netCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: netCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Automatically discover PCs on local network")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: mdnsSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.enableMdns
                                onToggled: function(v) {
                                    StreamingPreferences.enableMdns = v
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Automatically detect blocked connections")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: blockDetectSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.detectNetworkBlocking
                                onToggled: function(v) { StreamingPreferences.detectNetworkBlocking = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Auto-reconnect on no video ────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: autoReconnectSwitch.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Automatically reconnect if the host is slow to start")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Retries once when the video is late · a virtual display or an encoder warming up")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                }
                            }

                            OnOffSelector {
                                id: autoReconnectSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.autoReconnectNoVideo
                                onToggled: function(v) { StreamingPreferences.autoReconnectNoVideo = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // Auto-start Tailscale at StreamLight launch. When ON, Tailscale
                        // is started in the background on every StreamLight boot (only
                        // if it is not already running), so remote hosts reachable via
                        // their Tailscale IP can be discovered and streamed. The OFF
                        // toggle does NOT kill the running Tailscale instance — it only
                        // prevents the next launch. Requires the official installer
                        // from https://tailscale.com/download (Microsoft Store package
                        // is not supported).
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Auto-start Tailscale on launch")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Hosts reachable at their Tailscale address")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: tailscaleSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.tailscaleAutoStart
                                onToggled: function(v) {
                                    StreamingPreferences.tailscaleAutoStart = v
                                    // Persist immediately so the new value survives
                                    // the imminent restart (Yes) or any later quit.
                                    StreamingPreferences.save()
                                    if (v) {
                                        tailscaleRestartDialog.open()
                                    } else {
                                        tailscaleStopNoticeDialog.open()
                                    }
                                }
                            }
                        }
                    }
                }

                // ── HOST LINK SPEED ───────────────────────────────────────────
                Label {
                    text: qsTr("Host link speed")
                    // S37 (G5 D6): in sentence case, as Video's (S33).
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: linkCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: linkCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        ProfileLockNotice { active: settingsScreen._lockMatchLink }
                        StreamTweakOffNotice { active: settingsScreen._stOff }

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight + settingsScreen._px(18)
                            enabled: !settingsScreen._lockMatchLink && !settingsScreen._stOff
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: linkSwitch.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Match host link speed")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Before connecting, the host's wired link runs at this device's speed · no packet loss from a faster host link")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                    wrapMode: Text.Wrap
                                    width: parent.width
                                }
                                // The host half of the feature lives in StreamTweak: without it
                                // there is nothing on the other end to ask, and the client simply
                                // connects as it always did.
                                Label {
                                    text: qsTr("Needs StreamTweak 8.1.0 or later, with Let clients change the link speed on")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                    wrapMode: Text.Wrap
                                    width: parent.width
                                }
                            }

                            OnOffSelector {
                                id: linkSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.matchHostLinkSpeed
                                onToggled: function(v) {
                                    StreamingPreferences.matchHostLinkSpeed = v
                                    // Persist now rather than leaving it to this screen's
                                    // Component.onDestruction: a session that ends by killing
                                    // the app never runs that, and the setting silently
                                    // reverts to its default on the next launch.
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        // Never inert in silence: when the feature can't act, this row says
                        // why — Wi-Fi, a tunnel, or an adapter that reports no rate. Reads the
                        // default route, which answers "what is this device's wired link";
                        // a specific host may still be reached another way, and the host tile
                        // shows that case.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight + settingsScreen._px(8)

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: linkPill.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("This device")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: settingsScreen._linkDetail
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                    wrapMode: Text.Wrap
                                    width: parent.width
                                }
                            }

                            Rectangle {
                                id: linkPill
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                width: linkPillText.implicitWidth + settingsScreen._px(20)
                                height: settingsScreen._px(26)
                                radius: settingsScreen._px(5)
                                // Matches a selected SegmentedSelector pill: solid accent with dark
                                // text, so a live value reads the same everywhere in Settings.
                                // S37 (G4): a state, not a choice — neutral, never the accent.
                                color: Qt.rgba(Theme.text2.r, Theme.text2.g, Theme.text2.b, 0.10)
                                border.width: 0

                                Label {
                                    id: linkPillText
                                    anchors.centerIn: parent
                                    text: settingsScreen._linkPill
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxCaption
                                    font.bold: true
                                    color: settingsScreen._linkUsable ? settingsScreen._text : settingsScreen._textMut
                                }
                            }
                        }
                    }
                }
            }

            // ──────────────────────────────────────────────────────────────────
            //                              INTERFACE TAB
            //   The client's own look and behaviour. Was "Session" until 13/10/2026, with a
            //   HOST section above: those rows are in Video (While streaming) and StreamTweak
            //   (Launch) now, and so are Keep display awake and Discord.
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: interfaceTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("interface")
                // The position for Auto's sunrise and sunset, asked again as the tab shows (at most
                // every ten minutes): location switched on in Windows is picked up without a restart.
                // The Steam artwork row reads Steam's folders the same way, when the tab shows: a
                // shortcut added in Steam meanwhile is found without leaving Settings.
                onVisibleChanged: if (visible) {
                    Theme.refreshLocation()
                    steamArtworkRow.result = ""
                    SteamArtwork.refresh()
                }
                spacing: settingsScreen._px(16)

                Label {
                    text: qsTr("Appearance")
                    // S38 (08/12/2026, Marcello): Interface in cards by subject, titled in sentence case as Video's.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: ifaceLookCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: ifaceLookCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Theme (7.0.0) ─────────────────────────────────────
                        // Before the accent: the theme decides what the accent is drawn on.
                        // System follows Windows, live; Auto (13/10/2026) follows the sun or two
                        // set hours, with its rows below. The launch curtain stays dark in all
                        // four — see Theme.mode.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Row {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(8)

                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: qsTr("Theme")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                NewBadge { since: "7.0.0"; anchors.verticalCenter: parent.verticalCenter }
                            }

                            SegmentedSelector {
                                id: themeModeSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                // Indices are Theme.Mode: 0 Dark, 1 Light, 2 System, 3 Auto.
                                labels: [qsTr("Dark"), qsTr("Light"), qsTr("System"), qsTr("Auto")]
                                Binding on currentIndex { value: Theme.mode }
                                onActivated: function(idx) { Theme.mode = idx }
                            }
                        }
                        RowSeparator { }

                        // ── The automatic switch (13/10/2026) — with Auto only ──
                        // How it switches; with set hours, the two hours below. Hidden rows drop
                        // out of the focus chain by themselves, so the pad never lands on one.
                        // Sunrise and sunset are where Windows says this PC is: no position (location
                        // off, desktop apps not allowed, none found) greys that choice out and Auto
                        // runs on the set hours — Theme.effectiveAutoHow.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall
                            visible: Theme.mode === Theme.ModeAuto

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: themeAutoSelector.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Switch")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: Theme.locationState === 2
                                          ? qsTr("Sunrise and sunset need location turned on in Windows")
                                          : Theme.effectiveAutoHow === 1
                                            ? qsTr("Light between the two hours below")
                                          : Theme.locationState === 0
                                            ? qsTr("Reading the location from Windows…")
                                          : Theme.sunriseMinutes < 0 || Theme.sunsetMinutes < 0
                                            ? qsTr("No sunrise or sunset here today")
                                            : qsTr("Sunrise %1 · Sunset %2 here today · light between the two")
                                                  .arg(settingsScreen._hm(Theme.sunriseMinutes))
                                                  .arg(settingsScreen._hm(Theme.sunsetMinutes))
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: themeAutoSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                // Indices are Theme.autoHow: 0 the sun, 1 set hours. The one in
                                // force is drawn — set hours while there is no position.
                                labels: [qsTr("Sunrise & sunset"), qsTr("Set hours")]
                                disabledIndices: Theme.locationState === 2 ? [0] : []
                                Binding on currentIndex { value: Theme.effectiveAutoHow }
                                onActivated: function(idx) { Theme.autoHow = idx }
                            }
                        }
                        RowSeparator { visible: Theme.mode === Theme.ModeAuto && Theme.effectiveAutoHow === 1 }

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight
                            visible: Theme.mode === Theme.ModeAuto && Theme.effectiveAutoHow === 1

                            Label {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Light from")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                            }

                            TimeStepper {
                                id: lightFromStepper
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                minutes: Theme.lightFrom
                                onStepped: function(m) { Theme.lightFrom = m }
                            }
                        }
                        RowSeparator { visible: Theme.mode === Theme.ModeAuto && Theme.effectiveAutoHow === 1 }

                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight
                            visible: Theme.mode === Theme.ModeAuto && Theme.effectiveAutoHow === 1

                            Label {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Dark from")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                            }

                            TimeStepper {
                                id: darkFromStepper
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                minutes: Theme.darkFrom
                                onStepped: function(m) { Theme.darkFrom = m }
                            }
                        }
                        RowSeparator { visible: Theme.mode === Theme.ModeAuto }
                        // ── Accent colour ─────────────────────────────────────
                        // One colour drives the whole interface: the focus ring, the primary
                        // button, the active tab, the mark in the header. Semantic colours are
                        // deliberately NOT included — online stays green, a warning stays amber —
                        // or a red accent would make "online" read as an alarm.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Accent colour")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "7.0.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    // Each theme keeps its own accent (13/10/2026): this row edits
                                    // the one in force, and says which.
                                    text: Theme.light ? qsTr("Saved for the Light theme · each theme keeps its own")
                                                      : qsTr("Saved for the Dark theme · each theme keeps its own")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            // 7.0.0: one button that opens the palette (AccentPaletteDialog).
                            // The five pills and the hex field it replaces are inside it now —
                            // the pills as the vivid row, the field as its last line.
                            PillButton {
                                id: accentButton
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                swatch: Theme.accent
                                chevron: true
                                // The palette's name, or the code for a colour it does not name.
                                text: {
                                    var n = Theme.accentName(Theme.accent)
                                    return n.length > 0 ? n : Theme.accent.toString().toUpperCase()
                                }
                                onClicked: accentPaletteDialog.open()
                            }
                        }
                        RowSeparator { }

                        // ── Interface scale (7.0.0) ───────────────────────────
                        // On top of the automatic fit to the window (Theme.scalePercent). Applied
                        // at once, this screen included, so the choice is judged by looking.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Interface scale")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "7.0.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    text: qsTr("Text and controls, on top of the fit to the window")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: scaleSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                // Three steps since 09/10/2026 (Marcello): 80, 125 and 150 went.
                                readonly property var _values: [90, 100, 110]
                                labels: _values.map(function(v) { return v + "%" })
                                Binding on currentIndex { value: scaleSelector._values.indexOf(Theme.scalePercent) }
                                onActivated: function(idx) { Theme.scalePercent = _values[idx] }
                            }
                        }
                        RowSeparator { }

                        // ── GUI mode (dropdown) ───────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Window mode")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            SegmentedSelector {
                                id: uiModeSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Windowed"), qsTr("Maximized"), qsTr("Fullscreen")]
                                property var _values: [
                                    StreamingPreferences.UI_WINDOWED,
                                    StreamingPreferences.UI_MAXIMIZED,
                                    StreamingPreferences.UI_FULLSCREEN
                                ]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.uiDisplayMode
                                        for (var i = 0; i < uiModeSelector._values.length; i++) {
                                            if (uiModeSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                // Saved right away so the new value survives the restart
                                // (Yes) or any later quit — same shape as the Tailscale
                                // toggle. The window is not re-shown in the new mode here:
                                // the mode is read once when the window is built, so the
                                // only honest options are "restart now" or "next launch".
                                onActivated: function(idx) {
                                    if (StreamingPreferences.uiDisplayMode === _values[idx]) {
                                        return
                                    }
                                    StreamingPreferences.uiDisplayMode = _values[idx]
                                    StreamingPreferences.save()
                                    uiModeRestartDialog.open()
                                }
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Motion")
                    // S38 (08/12/2026, Marcello): Interface in cards by subject, titled in sentence case as Video's.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: ifaceMotionCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: ifaceMotionCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Reduce animations ─────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Reduce animations")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Turns off movement and glow outside the stream · worth it on battery")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: reduceAnimSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: Theme.reduceAnimations
                                onToggled: function(v) { Theme.reduceAnimations = v }
                            }
                        }
                        RowSeparator { }

                        // ── Unlock frame rate (8.0.0) ─────────────────────────
                        // The basic render loop advances animations on a 16 ms timer, so the
                        // interface moves at 60 whatever the screen; on, it follows the display
                        // (backend/uianimationdriver.h). Never during a stream.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Unlock frame rate")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "8.0.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    text: !Theme.unlockFrameRate
                                          ? qsTr("The interface moves at 60 fps; on, it follows the display's refresh rate")
                                          : Theme.interfaceRefreshHz() > 0
                                            ? qsTr("The interface moves at %1 Hz, the display's rate").arg(Theme.interfaceRefreshHz())
                                            : qsTr("The interface moves at the display's refresh rate")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: unlockFpsSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: Theme.unlockFrameRate
                                onToggled: function(v) { Theme.unlockFrameRate = v }
                            }
                        }
                        RowSeparator { }

                        // ── Startup animation (6.0.0) ─────────────────────────
                        // Read once at launch by AppShell, so a change shows at the next start.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Startup animation")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    // Reduce animations wins: say so, or On would look broken.
                                    text: Theme.reduceAnimations
                                          ? qsTr("Skipped while Reduce animations is on")
                                          : qsTr("Waves and logo before Home")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: startupAnimSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: Theme.startupAnimation
                                onToggled: function(v) { Theme.startupAnimation = v }
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Home and library")
                    // S38 (08/12/2026, Marcello): Interface in cards by subject, titled in sentence case as Video's.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: ifaceLibraryCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: ifaceLibraryCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Library layout (8.1.0, PR #46; 9.0.0 Shelf / Grid) ─
                        // The host page as the Shelf — GAMES and APPS in two rows of covers on the
                        // focused game's wallpaper (default) — or as the Grid, a wall of covers.
                        // Also switched on the page itself with the left-stick click or V.
                        // ⚠️ 9.0.0: "Host page background" (Waves / Game cover) is gone — the page
                        // stands on the focused game's wallpaper (plan §5).
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: libraryLayoutSelector.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Library layout")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "9.0.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: qsTr("The host page as two rows of covers or as a grid, also switched there with the left stick")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: libraryLayoutSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                labels: [qsTr("Shelf"), qsTr("Grid")]
                                Binding on currentIndex { value: Theme.libraryGrid ? 1 : 0 }
                                onActivated: function(idx) { Theme.libraryGrid = idx === 1 }
                            }
                        }
                        RowSeparator { }

                        // ── Grid cover size (8.1.0) ───────────────────────────
                        // Rows on screen, names included: Large 2, Medium 3, Small 4; the columns follow the width.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Row {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(8)
                                Label {
                                    text: qsTr("Grid cover size")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                NewBadge { since: "8.1.0"; anchors.verticalCenter: parent.verticalCenter }
                            }

                            SegmentedSelector {
                                id: gridCoverSizeSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                labels: [qsTr("Small"), qsTr("Medium"), qsTr("Large")]
                                Binding on currentIndex { value: Theme.libraryCoverSize }
                                onActivated: function(idx) { Theme.libraryCoverSize = idx }
                            }
                        }
                        RowSeparator { }

                        // ── Grid titles (8.1.0) ───────────────────────────────
                        // Off: covers only. A game without a cover still shows its name on the tile.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Row {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(8)
                                Label {
                                    text: qsTr("Grid titles")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                NewBadge { since: "8.1.0"; anchors.verticalCenter: parent.verticalCenter }
                            }

                            OnOffSelector {
                                id: gridTitlesSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: Theme.libraryShowTitles
                                onToggled: function(v) { Theme.libraryShowTitles = v }
                            }
                        }
                        RowSeparator { }

                        // ── Game art from the internet (9.0.0, plan phase 4) ──
                        // Off: only the addresses StreamTweak 10.5.0 gives — StreamLight never
                        // sends a game's name to Steam itself (§9.1, PRIVACY.md). GameArt.online.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: gameArtSwitch.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Game art from the internet")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "9.0.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: qsTr("Logos and wallpapers looked up on Steam by the game's name, when the host does not give them")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: gameArtSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: GameArt.online
                                onToggled: function(v) { GameArt.online = v }
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Controls")
                    // S38 (08/12/2026, Marcello): Interface in cards by subject, titled in sentence case as Video's.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: ifaceControlsCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: ifaceControlsCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Button icon set ───────────────────────────────────
                        // This row and the next only change how the interface draws the buttons it
                        // asks for, not what any input does — hence Interface, not Input or
                        // Shortcuts, where they lived before 6.3.0.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Button icon set")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Auto follows the connected pad · force a vendor for generic controllers")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: glyphSetSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                labels: [qsTr("Auto"), qsTr("Xbox"), qsTr("PlayStation"), qsTr("Nintendo"), qsTr("Steam")]
                                Binding on currentIndex { value: StreamingPreferences.glyphSet }
                                onActivated: function(idx) {
                                    StreamingPreferences.glyphSet = idx
                                    StreamingPreferences.save()
                                    SdlGamepadKeyNavigation.refreshGlyphPreference()
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Button prompts ────────────────────────────────────
                        // Issue #24: with Steam Input one controller also sends keyboard and mouse
                        // input, and the prompts flipped with every trackpad click. Auto is the
                        // InputHints rule; the other two pin the prompts regardless of input.
                        // 6.4.1: Controller also pins the navigation to the pad — the mouse points
                        // and clicks but never switches to mouse use (SdlGamepadKeyNavigation).
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Button prompts")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    text: qsTr("Controller keeps prompts and navigation on the pad · best for Steam Controller")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: inputPromptsSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                labels: [qsTr("Auto"), qsTr("Controller"), qsTr("Keyboard & mouse")]
                                property var _values: [
                                    StreamingPreferences.IP_AUTO,
                                    StreamingPreferences.IP_CONTROLLER,
                                    StreamingPreferences.IP_KEYBOARD_MOUSE
                                ]
                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.inputPrompts
                                        for (var i = 0; i < inputPromptsSelector._values.length; i++) {
                                            if (inputPromptsSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                onActivated: function(idx) {
                                    StreamingPreferences.inputPrompts = _values[idx]
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Navigation sounds (7.0.0, 14/10/2026) ─────────────
                        // Move, confirm and back, from the controller, the keyboard and (7.0.3)
                        // mouse clicks, never a hover. 7.0.3: the volume on the same row, 0–100,
                        // left of the switch. Saved and applied at once (UiSound).
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Navigation sounds")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "7.0.3"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    text: qsTr("Move, confirm and back, with a controller, the keyboard or the mouse")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            FocusFrame { anchors.fill: navSoundsVolume; anchors.margins: -6; target: navSoundsVolume }

                            // The pad and the keyboard step it by 5 and hear the step itself, as a
                            // Move at the new volume; a drag with the mouse plays Confirm on release.
                            ThemedSlider {
                                id: navSoundsVolume
                                anchors.right: navSoundsVolumeLabel.left
                                anchors.rightMargin: settingsScreen._px(12)
                                anchors.verticalCenter: parent.verticalCenter
                                width: settingsScreen._px(160)
                                enabled: UiSound.enabled
                                from: 0
                                to: 100
                                stepSize: 5
                                snapMode: Slider.SnapAlways
                                value: UiSound.volume
                                onMoved: UiSound.volume = Math.round(value)
                                onPressedChanged: if (!pressed) UiSound.play(UiSound.Confirm)
                            }

                            Label {
                                id: navSoundsVolumeLabel
                                anchors.right: navSoundsSwitch.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                width: settingsScreen._px(44)
                                horizontalAlignment: Text.AlignRight
                                text: UiSound.volume + "%"
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall
                                font.bold: true
                                color: UiSound.enabled ? Theme.inkText : Theme.text3
                            }

                            OnOffSelector {
                                id: navSoundsSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: UiSound.enabled
                                onToggled: function(v) { UiSound.enabled = v }
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Windows and Steam")
                    // S38 (08/12/2026, Marcello): Interface in cards by subject, titled in sentence case as Video's.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: ifaceStartCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: ifaceStartCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Start at sign-in (8.2.0, 28/10/2026) ──────────────
                        // A scheduled task starts StreamLight when the user signs in to
                        // Windows, and the opening animation stops on StreamLight / Windows
                        // desktop (StartupSplash, backend/signinlaunch.h). The switch shows
                        // Task Scheduler's truth, read back after every change.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: signInSwitch.left
                                anchors.rightMargin: settingsScreen._px(12)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Start at sign-in")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "8.2.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: SignInLaunch.lastError !== ""
                                          ? qsTr("Could not change it: %1").arg(SignInLaunch.lastError)
                                          : qsTr("Opens with a choice: StreamLight or the Windows desktop")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: SignInLaunch.lastError !== "" ? Theme.danger : settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: signInSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: SignInLaunch.enabled
                                onToggled: function(v) {
                                    if (!SignInLaunch.setEnabled(v)) {
                                        // Nothing changed, so the binding has nothing to re-assert:
                                        // move it once by hand, then hand it back to the truth.
                                        signInSwitch.checked = v
                                        signInSwitch.checked = Qt.binding(function() { return SignInLaunch.enabled })
                                    }
                                }
                            }
                        }
                        RowSeparator { visible: steamArtworkRow.visible }

                        // ── Steam artwork (7.0.0, issue #38) ──────────────────
                        // Puts StreamLight's pictures on its non-Steam shortcut, for the library and
                        // Big Picture. Beside the prompts because both are about running under Steam.
                        // Hidden without Steam; the button is Apply while there is something to
                        // write, Check again while no shortcut is found, and gone once applied.
                        // What is written and what is never touched: backend/steamartwork.h.
                        Item {
                            id: steamArtworkRow
                            width: parent.width
                            height: visible ? settingsScreen._rowHeightTall : 0
                            visible: SteamArtwork.state !== SteamArtwork.NoSteam

                            // What the last press did; cleared when the tab is shown again.
                            property string result: ""

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: steamArtworkBtn.visible ? steamArtworkBtn.left : parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("Steam artwork")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "7.0.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: steamArtworkRow.result.length > 0 ? steamArtworkRow.result : SteamArtwork.summary
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: steamArtworkRow.result.length > 0 ? Theme.inkText : settingsScreen._textDim
                                }
                            }

                            AboutLinkButton {
                                id: steamArtworkBtn
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                visible: SteamArtwork.state === SteamArtwork.Ready
                                         || SteamArtwork.state === SteamArtwork.NoShortcut
                                label: SteamArtwork.state === SteamArtwork.Ready ? qsTr("Apply") : qsTr("Check again")
                                onTriggered: {
                                    if (SteamArtwork.state === SteamArtwork.Ready) {
                                        steamArtworkRow.result = SteamArtwork.apply()
                                    } else {
                                        steamArtworkRow.result = ""
                                        SteamArtwork.refresh()
                                    }
                                }
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Clock")
                    // S38 (08/12/2026, Marcello): Interface in cards by subject, titled in sentence case as Video's.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: ifaceClockCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: ifaceClockCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Clock format ──────────────────────────────────────
                        // With the rows about what the app puts on screen, after the styling ones
                        // (Interface is ordered look → motion → prompts → content → streaming
                        // extras since 09/10/2026). Both drive the clock in the corner of Home — a setting and not the system
                        // locale, because the app is English-only and the locale would otherwise
                        // pick the order of the date fields on the user's behalf.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Clock format")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            SegmentedSelector {
                                id: clockFormatSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("24-hour"), qsTr("AM/PM")]
                                property var _values: [
                                    StreamingPreferences.CF_24H,
                                    StreamingPreferences.CF_12H
                                ]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.clockFormat
                                        for (var i = 0; i < clockFormatSelector._values.length; i++) {
                                            if (clockFormatSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                // Persisted on the change, not at this screen's
                                // Component.onDestruction: an app killed rather than closed never
                                // runs that, and the setting would revert.
                                onActivated: function(idx) {
                                    StreamingPreferences.clockFormat = _values[idx]
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Date format ───────────────────────────────────────
                        // The patterns are the labels: naming the orders instead ("day first")
                        // would be a word for a thing that is already legible as itself.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Date format")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            SegmentedSelector {
                                id: dateFormatSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: ["DD/MM/YYYY", "MM/DD/YYYY", "YYYY/MM/DD"]
                                property var _values: [
                                    StreamingPreferences.DF_DMY,
                                    StreamingPreferences.DF_MDY,
                                    StreamingPreferences.DF_YMD
                                ]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.dateFormat
                                        for (var i = 0; i < dateFormatSelector._values.length; i++) {
                                            if (dateFormatSelector._values[i] === v) return i
                                        }
                                        return -1
                                    }
                                }
                                onActivated: function(idx) {
                                    StreamingPreferences.dateFormat = _values[idx]
                                    StreamingPreferences.save()
                                }
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Warnings")
                    // S38 (08/12/2026, Marcello): Interface in cards by subject, titled in sentence case as Video's.
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: ifaceWarnCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: ifaceWarnCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Show connection quality warnings ──────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Show connection quality warnings")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: connWarnSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.connectionWarnings
                                onToggled: function(v) { StreamingPreferences.connectionWarnings = v; StreamingPreferences.save() }
                            }
                        }
                        RowSeparator { }

                        // ── Show configuration warnings ───────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeight

                            Label {
                                text: qsTr("Show configuration warnings")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                                color: settingsScreen._text
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            OnOffSelector {
                                id: configWarnSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: StreamingPreferences.configurationWarnings
                                onToggled: function(v) { StreamingPreferences.configurationWarnings = v; StreamingPreferences.save() }
                            }
                        }
                    }
                }

            }

            // ──────────────────────────────────────────────────────────────────
            //                              TV TAB (8.4.0)
            //   The LG TV follows this PC: on with its screen, off with sleep and shut down.
            //   StreamLightService.exe does the work, from boot on (StreamLight/service/); TvLink
            //   is its remote. Variant B of docs/mockups/tv/ (Marcello, 31/10/2026): the TV's own
            //   card first, then the rules — and "LG webOS TVs only" said on the card, as he asked.
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: tvTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("tv")
                spacing: settingsScreen._px(16)

                readonly property bool _ready: TvLink.serviceState === TvLink.Running
                readonly property bool _noService: TvLink.serviceState === TvLink.NotInstalled
                                                   || TvLink.serviceState === TvLink.CannotStart
                                                   || TvLink.serviceState === TvLink.Disabled
                // "PC · 1", "LG Soundbar · 2" — the TV's own names, with the number they stand for.
                readonly property var _inputLabels: TvLink.inputs.map(function(label, i) {
                    return label === "HDMI " + (i + 1) ? label : label + " · " + (i + 1)
                })

                // Asked every two seconds while the tab shows: the TV moves on its own (its remote,
                // this PC's screen), and the service may still be starting.
                Timer {
                    interval: 2000
                    repeat: true
                    triggeredOnStart: true
                    running: tvTab.visible && settingsScreen.visible
                    onTriggered: TvLink.refresh()
                }

                // ── THIS TV section ───────────────────────────────────────
                Label {
                    text: qsTr("This TV")
                    // S39 (G5 D6): in sentence case, as Video's (S33).
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: settingsScreen._px(148)

                    // The service is starting, or cannot be reached.
                    Column {
                        visible: !tvTab._ready
                        anchors.centerIn: parent
                        width: parent.width - settingsScreen._px(48)
                        spacing: settingsScreen._px(12)
                        Spinner {
                            visible: !tvTab._noService
                            running: visible && tvTab.visible
                            anchors.horizontalCenter: parent.horizontalCenter
                            implicitWidth: settingsScreen._px(34); implicitHeight: implicitWidth
                        }
                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: TvLink.serviceState === TvLink.NotInstalled
                                  ? qsTr("The StreamLight service is missing · install StreamLight again")
                                  : TvLink.serviceState === TvLink.CannotStart
                                    ? qsTr("The StreamLight service could not start")
                                    // 9.2.0 (#65): the setup keeps a Disabled set in Windows.
                                    : TvLink.serviceState === TvLink.Disabled
                                      ? qsTr("The StreamLight service is disabled in Windows · set it to Automatic in Services to use the TV")
                                      : qsTr("Starting the StreamLight service…")
                            font.family: Theme.family
                            font.pixelSize: Theme.pxBody
                            color: tvTab._noService ? Theme.danger : settingsScreen._textDim
                        }
                    }

                    // No TV yet: one sentence and the way in.
                    Column {
                        visible: tvTab._ready && !TvLink.paired
                        anchors.centerIn: parent
                        spacing: settingsScreen._px(12)
                        Label {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("No TV set up")
                            font.family: Theme.family
                            font.pixelSize: Theme.pxTitle
                            font.bold: true
                            color: settingsScreen._text
                        }
                        Label {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("The TV follows this PC: on with it, off with it · LG webOS TVs only")
                            font.family: Theme.family
                            font.pixelSize: Theme.pxBody
                            color: settingsScreen._textDim
                        }
                        AboutLinkButton {
                            id: tvSetupBtn
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: tvTab._ready && !TvLink.paired
                            label: qsTr("Set up a TV")
                            navLast: true
                            onTriggered: tvPairDialog.start()
                        }
                    }

                    // The TV: drawn as a screen showing its input, its name and state, and the
                    // three things to do with it.
                    Item {
                        visible: tvTab._ready && TvLink.paired
                        anchors.fill: parent

                        Rectangle {
                            id: tvScreen
                            anchors.left: parent.left
                            anchors.leftMargin: settingsScreen._px(24)
                            anchors.verticalCenter: parent.verticalCenter
                            width: settingsScreen._px(150)
                            height: settingsScreen._px(88)
                            radius: settingsScreen._px(6)
                            color: TvLink.tvOn ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.12)
                                               : Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.05)
                            border.color: TvLink.tvOn ? Theme.ink : Theme.lineHigh
                            border.width: 2
                            Label {
                                anchors.centerIn: parent
                                text: !TvLink.tvOn ? qsTr("off")
                                      : TvLink.showing > 0 ? "HDMI " + TvLink.showing : qsTr("on")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxTitle
                                font.bold: true
                                color: TvLink.tvOn ? Theme.inkText : Theme.text3
                            }
                        }

                        Column {
                            anchors.left: tvScreen.right
                            anchors.leftMargin: settingsScreen._px(22)
                            anchors.right: tvButtons.left
                            anchors.rightMargin: settingsScreen._px(16)
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: settingsScreen._px(6)

                            Row {
                                spacing: settingsScreen._px(8)
                                Label {
                                    text: TvLink.name
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxTitle
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                NewBadge { since: "8.4.0"; anchors.verticalCenter: parent.verticalCenter }
                            }
                            Row {
                                spacing: settingsScreen._px(8)
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: settingsScreen._px(8); height: width; radius: width / 2
                                    color: TvLink.certChanged ? Theme.warning : TvLink.tvOn ? Theme.online : Theme.text3
                                }
                                Label {
                                    // 8.5.0: the TV answered with another certificate than at pairing,
                                    // and the service sends it nothing until it is paired again.
                                    text: TvLink.certChanged ? qsTr("The TV's identity changed · use Change TV to pair it again")
                                          : !TvLink.tvOn ? qsTr("Off")
                                          : TvLink.showing > 0 && TvLink.showing === TvLink.input
                                            ? qsTr("On · showing this PC (HDMI %1)").arg(TvLink.showing)
                                          : TvLink.showing > 0 ? qsTr("On · showing HDMI %1").arg(TvLink.showing)
                                          : qsTr("On · showing something else")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: TvLink.certChanged ? Theme.warning : settingsScreen._textDim
                                }
                            }
                            Label {
                                width: parent.width
                                elide: Text.ElideRight
                                text: qsTr("LG webOS TVs only") + (TvLink.ip.length > 0 ? " · " + TvLink.ip : "")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall
                                color: settingsScreen._textMut
                            }
                        }

                        Row {
                            id: tvButtons
                            anchors.right: parent.right
                            anchors.rightMargin: settingsScreen._px(20)
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: settingsScreen._px(10)

                            AboutLinkButton {
                                id: tvPowerBtn
                                visible: tvTab._ready && TvLink.paired
                                label: TvLink.tvOn ? qsTr("Turn off") : qsTr("Turn on")
                                navDown: tvInputSelector
                                KeyNavigation.right: tvChangeBtn
                                onTriggered: TvLink.tvOn ? TvLink.turnOff() : TvLink.turnOn()
                            }
                            AboutLinkButton {
                                id: tvChangeBtn
                                label: qsTr("Change TV")
                                navDown: tvInputSelector
                                navUp: tvPowerBtn
                                KeyNavigation.left: tvPowerBtn
                                KeyNavigation.right: tvForgetBtn
                                onTriggered: tvPairDialog.start()
                            }
                            AboutLinkButton {
                                id: tvForgetBtn
                                label: qsTr("Forget")
                                navDown: tvInputSelector
                                navUp: tvPowerBtn
                                KeyNavigation.left: tvChangeBtn
                                onTriggered: TvLink.forget()
                            }
                        }
                    }
                }

                // ── FOLLOWS THIS PC section ───────────────────────────────
                Label {
                    visible: tvTab._ready && TvLink.paired
                    text: qsTr("Follows this PC")
                    // S39 (G5 D6): in sentence case, as Video's (S33).
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    // 9.0.0: inside its card's glass (SettingsCardGlass), drawn over it.
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                Rectangle {
                    visible: tvTab._ready && TvLink.paired
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: tvRulesCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: tvRulesCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── Input ─────────────────────────────────────────
                        // Found when pairing (the input the TV was showing, or the one it calls
                        // "PC"); here to correct it.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: tvInputSelector.left
                                anchors.rightMargin: settingsScreen._px(12)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)
                                Label {
                                    text: qsTr("Input")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: qsTr("Where this PC is plugged in; found when pairing")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: tvInputSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                labels: tvTab._inputLabels
                                Binding on currentIndex { value: TvLink.input - 1 }
                                onActivated: function(idx) { TvLink.setInput(idx + 1) }
                            }
                        }
                        RowSeparator { }

                        // ── Turn the TV on ────────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: tvOnSwitch.left
                                anchors.rightMargin: settingsScreen._px(12)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)
                                Label {
                                    text: qsTr("Turn the TV on")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: qsTr("When this PC starts, at the sign-in screen too")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: tvOnSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: TvLink.onAtStart
                                onToggled: function(v) { TvLink.setOnAtStart(v) }
                            }
                        }
                        RowSeparator { }

                        // ── Turn the TV off ───────────────────────────────
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: tvOffSwitch.left
                                anchors.rightMargin: settingsScreen._px(12)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)
                                Label {
                                    text: qsTr("Turn the TV off")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: qsTr("When this PC shuts down · a restart or sleep leaves it on")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            // An Off/On pair like the row above (03/11/2026): the TV no longer
                            // follows the screen, so "With the screen / Never" became just this.
                            OnOffSelector {
                                id: tvOffSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: TvLink.offAtShutdown
                                onToggled: function(v) { TvLink.setOffAtShutdown(v) }
                            }
                        }
                        RowSeparator { visible: TvLink.offAtShutdown }

                        // ── Only when it shows this PC ────────────────────
                        Item {
                            width: parent.width
                            height: visible ? settingsScreen._rowHeightTall : 0
                            visible: TvLink.offAtShutdown

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: tvOnlyPcSwitch.left
                                anchors.rightMargin: settingsScreen._px(12)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)
                                Label {
                                    text: qsTr("Only when it shows this PC")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: qsTr("Leaves the TV alone if it is on another input or app")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: tvOnlyPcSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                checked: TvLink.offOnlyIfShowingPc
                                onToggled: function(v) { TvLink.setOffOnlyIfShowingPc(v) }
                            }
                        }
                    }
                }
            }

            // ──────────────────────────────────────────────────────────────────
            //                              OVERLAY TAB
            //   Three cards: how it looks, what it will look like, and what goes on
            //   it. The old Off/Minimal/Default/Full profiles are gone — they were
            //   three fixed answers to a question only the user can answer, and the
            //   one that made the overlay small enough for a 1080p handheld did not
            //   exist. From issue #9 (@Soladus).
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: overlayTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("overlay")
                spacing: settingsScreen._px(16)

                // The overlays' own faces and colours (8.3.0, mockup in docs/mockups/overlay-redesign):
                // the app's DM Sans and JetBrains Mono, and the theme's stage palette — the overlays
                // sit on video, so they always take the dark values. The same numbers as
                // OverlayManager's, so the preview is the overlay and not something like it.
                readonly property string _sans: Theme.family
                readonly property string _mono: "JetBrains Mono"
                readonly property color _oText:   "#f3f7f8"
                readonly property color _oText2:  "#a2b2ba"
                readonly property color _oText3:  "#758790"
                readonly property color _oOnline: "#4ade80"
                readonly property color _oLine:   "#14ffffff"
                readonly property color _oFrame:  "#40ffffff"
                // The accent as the dark theme has it (9.0.0: only the panel's focus and gauge).
                readonly property color _oAccent: Theme.darkAccent
                // A text size of the card or the bar, never under 12 px at 1080p — the overlay's
                // own floor (overlaymanager.cpp, sansFont/monoFont, S52).
                function _opx(v) { return Math.round(Math.max(12, v)) }

                // Read through properties rather than calling the invokables straight from a
                // binding: a binding that only calls a function registers no dependency, so the
                // preview would keep the colours it happened to be built with. Same trap as
                // PadGlyph's resolver — see its comment.
                // The card and the bar keep their own choice of lines (8.3.0). Since 9.2.0 both are
                // set on this page at once — there is no Layout to say which one is being edited
                // (§122.4): the card's lines in the card, the bar's figures in the bar.
                readonly property int   _cardMask: StreamingPreferences.overlayItems
                readonly property int   _barMask: StreamingPreferences.overlayBarItems
                function _setCardMask(mask) {
                    StreamingPreferences.overlayItems = mask
                    StreamingPreferences.save()
                }
                function _setBarMask(mask) {
                    StreamingPreferences.overlayBarItems = mask
                    StreamingPreferences.save()
                }
                readonly property int   _transpSel: StreamingPreferences.overlayTransparency
                readonly property int   _sizeSel:  StreamingPreferences.overlayFontSize
                readonly property color _boxColor: overlayTab._transpSel >= 0
                                                   ? StreamingPreferences.overlayBoxColorValue() : "#eb0f1519"
                // Small / Medium / Large on the overlays' unit: 1 unit = 1 px at 1080p.
                readonly property real  _sizeFactor: overlayTab._sizeSel >= 0
                                                     ? StreamingPreferences.overlaySizeFactor() : 1

                // Which top corner the card takes; the Quick menu takes the other side (9.2.0).
                readonly property bool _statsRight:
                    StreamingPreferences.overlayPosition === StreamingPreferences.OVP_TOP_RIGHT

                // What the bar shows for one item — label, value, unit — with illustrative numbers
                // in step with the card's rows below; buildOverlayBar in ffmpeg.cpp is the
                // authority. null for the one item with no short form, which the bar leaves to the
                // card.
                function barPartsFor(defIndex) {
                    var bit = itemDefs[defIndex].bit
                    if (bit === StreamingPreferences.OI_VIDEO)
                        return [["", settingsScreen._pyroWave ? "1080p60 PyroWave" : "1080p60 HEVC", ""]]
                    if (bit === StreamingPreferences.OI_BITRATE)
                        return [["Bandwidth", (_barMask & StreamingPreferences.OI_BITRATE_PEAK)
                                              ? "41.2 / 58.4" : "41.2", "Mbps"]]
                    if (bit === StreamingPreferences.OI_FRAMERATES)   return [["FPS", "60.0", ""]]
                    if (bit === StreamingPreferences.OI_HOST_LATENCY) return [["Host", "2.1", "ms"]]
                    // With PyroWave the stream adds the frames shown with lost packets (#26).
                    if (bit === StreamingPreferences.OI_NET_DROPS)
                        return settingsScreen._pyroWave ? [["Frame loss", "0.10", "%"], ["Partial", "0.00", "%"]]
                                                        : [["Frame loss", "0.10", "%"]]
                    if (bit === StreamingPreferences.OI_JITTER_DROPS) return [["Pacing", "0.02", "%"]]
                    if (bit === StreamingPreferences.OI_LATENCY)      return [["Network", "11", "ms"]]
                    if (bit === StreamingPreferences.OI_DECODE_TIME)  return [["Decode", "3.2", "ms"]]
                    if (bit === StreamingPreferences.OI_QUEUE_DELAY)  return [["Queue", "0.4", "ms"]]
                    if (bit === StreamingPreferences.OI_RENDER_TIME)  return [["Render", "1.1", "ms"]]
                    if (bit === StreamingPreferences.OI_VRR)          return [["VRR", "99.62", "%"]]
                    if (bit === StreamingPreferences.OI_HOST_METRICS) return [["GPU", "47", "%"], ["CPU", "18", "%"]]
                    return null
                }

                function _defIndexOf(bit) {
                    for (var i = 0; i < itemDefs.length; i++) {
                        if (itemDefs[i].bit === bit) return i
                    }
                    return -1
                }

                // The bar's own order (8.3.0), the issue's: the figures watched first, the
                // diagnostics after, Presentation cadence (card only) last. buildOverlayBar adds
                // its entries in the same order.
                readonly property var barOrder: [
                    _defIndexOf(StreamingPreferences.OI_VIDEO), _defIndexOf(StreamingPreferences.OI_FRAMERATES),
                    _defIndexOf(StreamingPreferences.OI_BITRATE), _defIndexOf(StreamingPreferences.OI_HOST_LATENCY),
                    _defIndexOf(StreamingPreferences.OI_LATENCY), _defIndexOf(StreamingPreferences.OI_DECODE_TIME),
                    _defIndexOf(StreamingPreferences.OI_QUEUE_DELAY), _defIndexOf(StreamingPreferences.OI_RENDER_TIME),
                    _defIndexOf(StreamingPreferences.OI_NET_DROPS), _defIndexOf(StreamingPreferences.OI_JITTER_DROPS),
                    _defIndexOf(StreamingPreferences.OI_VRR), _defIndexOf(StreamingPreferences.OI_HOST_METRICS),
                    _defIndexOf(StreamingPreferences.OI_CADENCE)
                ]

                // The card's sections and the items in each, in buildOverlayCard's order.
                readonly property var cardSections: [
                    { title: "Stream", items: [_defIndexOf(StreamingPreferences.OI_VIDEO),
                                                _defIndexOf(StreamingPreferences.OI_FRAMERATES),
                                                _defIndexOf(StreamingPreferences.OI_BITRATE)] },
                    { title: "Network", items: [_defIndexOf(StreamingPreferences.OI_LATENCY),
                                                 _defIndexOf(StreamingPreferences.OI_NET_DROPS),
                                                 _defIndexOf(StreamingPreferences.OI_JITTER_DROPS)] },
                    { title: "This device", items: [_defIndexOf(StreamingPreferences.OI_DECODE_TIME),
                                                     _defIndexOf(StreamingPreferences.OI_QUEUE_DELAY),
                                                     _defIndexOf(StreamingPreferences.OI_RENDER_TIME),
                                                     _defIndexOf(StreamingPreferences.OI_CADENCE),
                                                     _defIndexOf(StreamingPreferences.OI_VRR)] },
                    // ⚠️ No binding on the mask in this list: a new list rebuilds every row, and
                    // the row just toggled with A took the focus with it (30/10/2026). The
                    // "· StreamTweak" of the title is added where the title is drawn.
                    { title: "Host", host: true,
                      items: [_defIndexOf(StreamingPreferences.OI_HOST_LATENCY),
                              _defIndexOf(StreamingPreferences.OI_HOST_METRICS)] }
                ]

                /*
                 * One list drives the switches and the preview, so the two cannot drift apart.
                 * `rows` is what buildOverlayCard writes for that item, as label and value, with
                 * illustrative numbers — if a row changes there, it changes here.
                 */
                readonly property var itemDefs: [
                    { bit: StreamingPreferences.OI_VIDEO,
                      name: qsTr("Video stream"),
                      desc: qsTr("Resolution, frame rate and codec"),
                      rows: [["Video", "1920×1080 · 60 FPS"], ["Codec", "HEVC"]] },
                    { bit: StreamingPreferences.OI_BITRATE,
                      name: qsTr("Bitrate"),
                      desc: qsTr("How much video is actually arriving"),
                      rows: [["Bandwidth", "41.2 Mbps"]] },
                    // ⚠️ OI_BITRATE_PEAK is deliberately NOT here. Every entry in this list is
                    // something the overlay shows; the peak is not one — it changes what the
                    // bandwidth says. It lives with the style settings instead.
                    { bit: StreamingPreferences.OI_FRAMERATES,
                      name: qsTr("Frame rate breakdown"),
                      desc: qsTr("Frames arriving, decoded and drawn, as three separate figures · the bar shows the drawn one"),
                      rows: [["Received", "60.0 FPS"], ["Decoded", "60.0 FPS"], ["Rendered", "60.0 FPS"]] },
                    { bit: StreamingPreferences.OI_HOST_LATENCY,
                      name: qsTr("Host processing latency"),
                      desc: qsTr("How long the host takes to capture and encode each frame"),
                      rows: [["Processing", "2.1 ms · max 4.8"]] },
                    { bit: StreamingPreferences.OI_NET_DROPS,
                      name: qsTr("Network frame drops"),
                      desc: qsTr("Frames the connection lost on the way here; with PyroWave, also those shown with lost packets · red from 1%"),
                      rows: [["Frame loss", "0.10 %"]] },
                    { bit: StreamingPreferences.OI_JITTER_DROPS,
                      name: qsTr("Pacing frame drops"),
                      desc: qsTr("Frames this device discarded to keep the picture on time; with PyroWave, also those skipped before decoding"),
                      rows: [["Pacing drops", "0.02 %"]] },
                    { bit: StreamingPreferences.OI_LATENCY,
                      name: qsTr("Network latency"),
                      desc: qsTr("Round trip to the host, and how much it wanders · red over 60 ms"),
                      rows: [["Latency", "11 ms ±2"]] },
                    { bit: StreamingPreferences.OI_DECODE_TIME,
                      name: qsTr("Decoding time"),
                      desc: qsTr("How long this device takes to decode a frame · red past one frame"),
                      rows: [["Decode", "3.21 ms"], ["Decoder wait", "0.10 ms"]] },
                    { bit: StreamingPreferences.OI_QUEUE_DELAY,
                      name: qsTr("Frame queue delay"),
                      desc: qsTr("How long decoded frames wait before being drawn"),
                      rows: [["Queue", "0.40 ms"]] },
                    { bit: StreamingPreferences.OI_RENDER_TIME,
                      name: qsTr("Rendering time"),
                      desc: qsTr("Drawing, including the wait for the monitor's V-sync"),
                      rows: [["Render", "1.10 ms"]] },
                    { bit: StreamingPreferences.OI_CADENCE,
                      name: qsTr("Presentation cadence"),
                      desc: qsTr("How long each frame is held on screen and how long presenting it blocks · the measurement behind Fractional V-Sync · card only"),
                      rows: [["Cadence", "2:2 · 2.00 v/f"], ["Present wait", "0.31 ms · max 0.90"]] },
                    { bit: StreamingPreferences.OI_VRR,
                      name: qsTr("VRR pacing"),
                      desc: qsTr("How evenly VRR presents frames, or why it is not running"),
                      rows: [["VRR", "99.62 % of 99.50"]] },
                    { bit: StreamingPreferences.OI_HOST_METRICS,
                      name: qsTr("Host metrics"),
                      desc: qsTr("GPU, encoder, temperature, VRAM, CPU and outbound network · needs StreamTweak on the host"),
                      rows: [["GPU", "47 %"], ["Encoder", "12 %"], ["GPU temp", "62 °C"], ["VRAM", "4.0 / 8.0 GB"],
                             ["CPU", "18 %"], ["Net TX", "41 Mbps"]] }
                ]

                // The rows one item shows. Only the bandwidth varies, because its peak is a
                // modifier of that row rather than a row of its own.
                // With PyroWave the stream writes a few rows more, and they are shown here too
                // (30/10/2026): the preview said "Frame loss" where the stream also said
                // "Partial". settingsScreen._pyroWave is the global codec, the best guess there is.
                function rowsFor(defIndex) {
                    var d = itemDefs[defIndex]
                    var pyro = settingsScreen._pyroWave
                    if (d.bit === StreamingPreferences.OI_BITRATE && (_cardMask & StreamingPreferences.OI_BITRATE_PEAK)) {
                        return [["Bandwidth", "41.2 · peak 58.4 Mbps"]]
                    }
                    if (pyro && d.bit === StreamingPreferences.OI_VIDEO)
                        return [["Video", "1920×1080 · 60 FPS"], ["Codec", "PyroWave"]]
                    if (pyro && d.bit === StreamingPreferences.OI_NET_DROPS)
                        return [["Frame loss", "0.10 %"], ["Partial frames", "0.00 %"], ["Rejected", "0.00 %"]]
                    if (pyro && d.bit === StreamingPreferences.OI_JITTER_DROPS)
                        return [["Pacing drops", "0.02 %"], ["Skipped", "0.00 %"]]
                    if (pyro && d.bit === StreamingPreferences.OI_HOST_METRICS)
                        return [["GPU", "47 %"], ["Encoder", "n/a · PyroWave"], ["GPU temp", "62 °C"],
                                ["VRAM", "4.0 / 8.0 GB"], ["CPU", "18 %"], ["Net TX", "41 Mbps"]]
                    return d.rows
                }

                // The three ready-made sets of each shape. Anything else is Custom, which is
                // reported beside the group rather than offered inside it — see PresetRow.

                // The bar's own (8.3.0), on the premise that a bar is chosen to show less:
                // Minimal = is it smooth, does the network answer, is anything lost; Default = the
                // five figures of issue #47; Full = the whole picture that still fits one line at
                // 1080p with the Small font. Queue, Render and Pacing are diagnostics, left to Custom.
                // ⚠️ Minimal and Default are OI_MINIMAL and OI_DEFAULT for the card too (30/10/2026):
                // the same items in both shapes, and the Default's are the only ones ever drawn red
                // (overlayWarnings in ffmpeg.cpp). Only Full differs: everything, for the card.
                readonly property var barPresetMasks: [
                    StreamingPreferences.OI_MINIMAL,

                    StreamingPreferences.OI_DEFAULT,

                    StreamingPreferences.OI_VIDEO | StreamingPreferences.OI_FRAMERATES |
                    StreamingPreferences.OI_BITRATE | StreamingPreferences.OI_HOST_LATENCY |
                    StreamingPreferences.OI_LATENCY | StreamingPreferences.OI_DECODE_TIME |
                    StreamingPreferences.OI_NET_DROPS | StreamingPreferences.OI_VRR |
                    StreamingPreferences.OI_HOST_METRICS
                ]

                readonly property var cardPresetMasks: [
                    StreamingPreferences.OI_MINIMAL,

                    StreamingPreferences.OI_DEFAULT,

                    StreamingPreferences.OI_ALL
                ]


                // What the status line under the box is saying, driven by whatever has focus.
                property string focusedDesc: ""

                /*
                 * 9.2.0 (§122.4, mockup A «Sezioni» in docs/mockups/menu-rapido). The Card and the
                 * Bar each have a shortcut of their own, so the Layout row went and the page is in
                 * sections — General, Bar, Card — over a preview with all four surfaces of the
                 * stream, each beside the pad shortcut that opens it. The Quick menu has nothing to
                 * set: it is only in the preview.
                 */

                // The pad shortcut that opens one of the surfaces, as Settings → Shortcuts has it
                // now: the side the Card and the Quick menu follow, a rebind, an Off.
                component ComboGlyphs: Row {
                    id: cg
                    property int action: -1
                    property int size: settingsScreen._px(22)
                    property color offColor: settingsScreen._textDim
                    property int offPixelSize: Theme.pxSmall
                    // `revision` in the binding: a call alone registers no dependency.
                    readonly property var _sc: {
                        var r = ShortcutManager.revision
                        return cg.action >= 0 ? ShortcutManager.padShortcut(cg.action) : ({})
                    }
                    spacing: Math.round(size * 0.22)
                    Repeater {
                        model: cg._sc.enabled ? cg._sc.buttons : []
                        delegate: PadGlyph {
                            buttonKey: modelData.key
                            label: modelData.label
                            size: cg.size
                            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                        }
                    }
                    Label {
                        visible: cg._sc.enabled === false
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Off · set in Shortcuts")
                        font.family: Theme.family
                        font.pixelSize: cg.offPixelSize
                        color: cg.offColor
                    }
                }

                // A section's title, the shortcut that opens its surface beside the words.
                component OverlaySectionTitle: Label {
                    id: ost
                    property int padAction: -1
                    // Named so SettingsCardGlass takes it into the card below (S33).
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    topPadding: settingsScreen._px(12)
                    z: 1
                    ComboGlyphs {
                        visible: ost.padAction >= 0
                        action: ost.padAction
                        size: settingsScreen._px(20)
                        x: ost.leftPadding + ost.contentWidth + settingsScreen._px(12)
                        y: ost.topPadding + (ost.contentHeight - height) / 2
                    }
                }

                // A shape's Preset: three ready-made sets, and Custom beside them — not a fourth
                // choice, what the selection is called once it stops matching any of the three.
                component PresetRow: Item {
                    id: pr
                    property var masks: []
                    property int mask: 0
                    property string desc: ""
                    signal picked(int newMask)
                    // -1 means Custom: no preset matches, so nothing in the group is highlighted.
                    readonly property int presetIndex: {
                        for (var i = 0; i < pr.masks.length; i++) {
                            if (pr.masks[i] === pr.mask) return i
                        }
                        return -1
                    }
                    width: parent ? parent.width : 0
                    height: settingsScreen._rowHeightTall

                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: settingsScreen._px(16)
                        // ⚠️ prRow, not the selector inside it: QML drops an anchor to a
                        // non-sibling in silence, and the column folds over itself.
                        anchors.right: prRow.left
                        anchors.rightMargin: settingsScreen._px(16)
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: settingsScreen._px(3)
                        Label {
                            text: qsTr("Preset")
                            font.family: Theme.family
                            font.pixelSize: Theme.pxBody
                            font.bold: true
                            color: settingsScreen._text
                        }
                        Label {
                            width: parent.width
                            wrapMode: Text.WordWrap
                            text: pr.desc
                            font.family: Theme.family
                            font.pixelSize: Theme.pxSmall
                            color: settingsScreen._textDim
                        }
                    }

                    Row {
                        id: prRow
                        anchors.right: parent.right
                        anchors.rightMargin: settingsScreen._px(16)
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: settingsScreen._px(10)

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: pr.presetIndex < 0
                            width: prCustom.implicitWidth + settingsScreen._px(22)
                            height: settingsScreen._px(30)
                            radius: settingsScreen._px(5)
                            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.16)
                            border.color: Qt.rgba(Theme.ink.r, Theme.ink.g, Theme.ink.b, 0.55)
                            border.width: 1
                            Label {
                                id: prCustom
                                anchors.centerIn: parent
                                text: qsTr("Custom")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall
                                font.bold: true
                                color: Theme.inkText
                            }
                        }

                        SegmentedSelector {
                            anchors.verticalCenter: parent.verticalCenter
                            labels: [qsTr("Minimal"), qsTr("Default"), qsTr("Full")]
                            Binding on currentIndex { value: pr.presetIndex }
                            onActivated: function(idx) { pr.picked(pr.masks[idx]) }
                        }
                    }
                }

                // ── General ───────────────────────────────────────────────────
                OverlaySectionTitle { text: qsTr("General") }
                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: overlayCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: overlayCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        // ── At stream start ───────────────────────────────────
                        // Was the Off/On of "Performance overlay" and, until 9.1.x, the Layout row
                        // beside it. The in-stream shortcuts write the same two preferences, so this
                        // says what was on screen when the last stream ended.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: startShowSelector.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Row {
                                    spacing: settingsScreen._px(8)
                                    Label {
                                        text: qsTr("At stream start")
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxBody
                                        font.bold: true
                                        color: settingsScreen._text
                                    }
                                    NewBadge { since: "9.2.0"; anchors.verticalCenter: parent.verticalCenter }
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: qsTr("Which performance overlay is up when a stream begins · while streaming, its shortcut shows and hides it")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: startShowSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Off"), qsTr("Card"), qsTr("Bar")]
                                Binding on currentIndex {
                                    value: !StreamingPreferences.showPerfOverlay ? 0
                                         : StreamingPreferences.overlayLayout === StreamingPreferences.OVL_BAR ? 2 : 1
                                }
                                onActivated: function(idx) {
                                    if (idx === 0) {
                                        StreamingPreferences.showPerfOverlay = false
                                    }
                                    else {
                                        StreamingPreferences.overlayLayout = idx === 2 ? StreamingPreferences.OVL_BAR
                                                                                       : StreamingPreferences.OVL_CARD
                                        StreamingPreferences.showPerfOverlay = true
                                    }
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Size ──────────────────────────────────────────────
                        // 8.3.0: a factor on a unit that follows the window's height, so the
                        // three sizes look the same at 1080p and at 4K (they were pixels).
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: overlaySizeSelector.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Size")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    // The Quick menu and Stream settings are controls, always Medium.
                                    text: qsTr("The Card and the Bar")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: overlaySizeSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Small"), qsTr("Medium"), qsTr("Large")]
                                property var _values: [
                                    StreamingPreferences.OFS_SMALL,
                                    StreamingPreferences.OFS_MEDIUM,
                                    StreamingPreferences.OFS_LARGE
                                ]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.overlayFontSize
                                        for (var i = 0; i < overlaySizeSelector._values.length; i++) {
                                            if (overlaySizeSelector._values[i] === v) return i
                                        }
                                        return 1
                                    }
                                }
                                onActivated: function(idx) {
                                    StreamingPreferences.overlayFontSize = _values[idx]
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Transparency ──────────────────────────────────────
                        // Five steps rather than a slider: a slider is the one control on this
                        // page that needs its own hold-to-accelerate code to be usable with a
                        // thumbstick, and nobody is hunting for 37% here.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: overlayTranspSelector.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Transparency")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: qsTr("How much of the game shows through the Card and the Bar")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: overlayTranspSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: ["0%", "15%", "30%", "45%", "60%"]
                                property var _values: [0, 15, 30, 45, 60]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.overlayTransparency
                                        for (var i = 0; i < overlayTranspSelector._values.length; i++) {
                                            if (overlayTranspSelector._values[i] === v) return i
                                        }
                                        return 0
                                    }
                                }
                                onActivated: function(idx) {
                                    StreamingPreferences.overlayTransparency = _values[idx]
                                    StreamingPreferences.save()
                                }
                            }
                        }
                        RowSeparator { }

                        // ── Bitrate peak ──────────────────────────────────────
                        // Not a line: it appends the windowed peak to the bandwidth. 9.2.0: one
                        // switch for both shapes, written into both their masks; greyed when
                        // neither shows the bandwidth.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall
                            enabled: ((overlayTab._cardMask | overlayTab._barMask) & StreamingPreferences.OI_BITRATE) !== 0
                            opacity: enabled ? 1.0 : 0.4

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: bitratePeakSwitch.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Bitrate peak")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: qsTr("Adds the highest of the last few seconds to the bandwidth")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            OnOffSelector {
                                id: bitratePeakSwitch
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                // On when both shapes add it; a mix (from before 9.2.0) reads Off, and On
                                // then gives it to both.
                                checked: (overlayTab._cardMask & overlayTab._barMask & StreamingPreferences.OI_BITRATE_PEAK) !== 0
                                onToggled: function(v) {
                                    var peak = StreamingPreferences.OI_BITRATE_PEAK
                                    StreamingPreferences.overlayItems = v ? (overlayTab._cardMask | peak) : (overlayTab._cardMask & ~peak)
                                    StreamingPreferences.overlayBarItems = v ? (overlayTab._barMask | peak) : (overlayTab._barMask & ~peak)
                                    StreamingPreferences.save()
                                }
                            }
                        }
                    }
                }

                // ── Bar ───────────────────────────────────────────────────────
                OverlaySectionTitle { text: qsTr("Bar"); padAction: ShortcutManager.PAD_BAR }
                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: barSecCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: barSecCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        PresetRow {
                            masks: overlayTab.barPresetMasks
                            mask: overlayTab._barMask
                            desc: qsTr("One line at the top centre · then switch figures on and off in the preview")
                            onPicked: function(m) { overlayTab._setBarMask(m) }
                        }
                    }
                }

                // ── Card ──────────────────────────────────────────────────────
                OverlaySectionTitle { text: qsTr("Card"); padAction: ShortcutManager.PAD_STATS }
                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    SettingsCardGlass {}
                    implicitHeight: cardSecCol.implicitHeight + settingsScreen._px(8)

                    Column {
                        id: cardSecCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: settingsScreen._px(4)
                        spacing: 0

                        PresetRow {
                            masks: overlayTab.cardPresetMasks
                            mask: overlayTab._cardMask
                            desc: qsTr("A box in a top corner · then switch lines on and off in the preview")
                            onPicked: function(m) { overlayTab._setCardMask(m) }
                        }
                        RowSeparator { }

                        // ── Position ──────────────────────────────────────────
                        // Top edge only: the bottom is where games put their HUD and subtitles.
                        // 9.2.0: the corner also decides the D-pad — towards it the Card, the
                        // other way the Quick menu, which opens on that side.
                        Item {
                            width: parent.width
                            height: settingsScreen._rowHeightTall

                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: settingsScreen._px(16)
                                anchors.right: overlayPositionSelector.left
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: settingsScreen._px(3)

                                Label {
                                    text: qsTr("Position")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: settingsScreen._text
                                }
                                Label {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    text: qsTr("The Card's corner · the Quick menu opens on the other side")
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                }
                            }

                            SegmentedSelector {
                                id: overlayPositionSelector
                                anchors.right: parent.right
                                anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter

                                labels: [qsTr("Top left"), qsTr("Top right")]
                                property var _values: [
                                    StreamingPreferences.OVP_TOP_LEFT,
                                    StreamingPreferences.OVP_TOP_RIGHT
                                ]

                                Binding on currentIndex {
                                    value: {
                                        var v = StreamingPreferences.overlayPosition
                                        for (var i = 0; i < overlayPositionSelector._values.length; i++) {
                                            if (overlayPositionSelector._values[i] === v) return i
                                        }
                                        return 0
                                    }
                                }
                                onActivated: function(idx) {
                                    StreamingPreferences.overlayPosition = _values[idx]
                                    StreamingPreferences.save()
                                }
                            }
                        }
                    }
                }

                // ── Preview ───────────────────────────────────────────────────
                Label {
                    text: qsTr("Preview")
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true
                    color: settingsScreen._textMut
                    leftPadding: settingsScreen._px(18)
                    topPadding: settingsScreen._px(12)
                    z: 1
                }

                // What the line or figure under the cursor is. Above the box and not below it: it
                // is read on the way in.
                Label {
                    width: parent.width
                    leftPadding: settingsScreen._px(14)
                    wrapMode: Text.WordWrap
                    text: overlayTab.focusedDesc.length > 0
                          ? overlayTab.focusedDesc
                          : qsTr("Select a line of the Card or a figure of the Bar to switch it on or off")
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    color: settingsScreen._textDim
                }

                /*
                 * The list IS the preview.
                 *
                 * There used to be two objects here: thirteen switches with descriptions, and a
                 * separate preview further down. That arrangement asked the eye to correlate the
                 * row you were touching with a box somewhere else on the page — and with a
                 * controller it was worse than that, because the preview held nothing focusable,
                 * so the pad could not reach it at all and you were toggling blind.
                 *
                 * So the box became the control. Each item is focusable and A turns it on or off,
                 * in the face, colours and transparency it will have while streaming. Items that
                 * are off stay where they are, dimmed: nothing jumps as you work, and you turn one
                 * back on where you left it.
                 *
                 * 8.3.0: drawn as the redesigned overlays, on a 1080p screen in small. 9.2.0: all four
                 * surfaces at once — the bar at the top, the card and the Quick menu in the band under
                 * it, the Stream Settings panel at the bottom — each with the pad shortcut that opens
                 * it. The overlays' unit is one pixel of that screen, so Small / Medium / Large keep
                 * their real proportions here.
                 */
                Rectangle {
                    id: itemsStrip
                    // Never wider than the screen it shows: the scale stops at 1, and a wider strip
                    // left the 1920 screen against its left edge — the corner and the centre of the
                    // preview were no longer those of the strip (30/10/2026).
                    width: Math.min(parent.width, 1920 + _inset * 2)
                    x: (parent.width - width) / 2
                    radius: 8
                    // A wash, no grey line (25/11/2026, the audit of plan phase 3).
                    color: Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.05)

                    readonly property int _inset: 13
                    readonly property real _scale: Math.min(1, (width - _inset * 2) / 1920)
                    implicitHeight: Math.round(overlayScreen.height * _scale) + _inset * 2

                    // A surface, not a scene: transparency is the one setting that does not
                    // exist on its own — over a panel the box's own colour it cannot be judged.
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 1
                        radius: parent.radius - 1
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.0; color: "#2f4152" }
                            GradientStop { position: 0.5; color: "#3e5568" }
                            GradientStop { position: 1.0; color: "#2f4152" }
                        }
                    }

                    Item {
                        id: overlayScreen
                        x: itemsStrip._inset
                        y: itemsStrip._inset
                        width: 1920
                        // 9.2.0: all four at once (§122.4). The Bar at the top; under its chip the
                        // band of the Card and the Quick menu — in the stream the Card sits at the top
                        // and the menu in the middle, but never with the Bar or the panel, so here they
                        // move to keep clear; then Stream settings under them, at the bottom.
                        readonly property real _bandTop: 24 + barPreview.height * barPreview.scale + 80
                        readonly property real _panelTop: Math.max(statsCard.y + statsCard.height,
                                                                   menuPreview.y + menuPreview.height) + 80 + 64
                        height: _panelTop + panelCard.height + 36
                        transformOrigin: Item.TopLeft
                        scale: itemsStrip._scale

                        // ⚠️ The Bar before the Card in this tree (9.2.0): the D-pad's down is Tab here,
                        // and Tab walks the tree — so the figures at the top of the screen come first,
                        // then the card's lines under them, as the eye reads it.
                        // ── The bar (OverlayManager::buildBarSurface) ───────────────────
                        // Every figure, in the bar's order; off ones faded in place, Presentation
                        // cadence greyed to say it stays in the card. Wider than the bar may be
                        // in the stream (85% of 1920), it is scaled to fit here instead of wrapping.
                        // ⚠️ The fit is worked out for Large (1.2, overlaySizeFactor()) and kept for
                        // every size: fitted to its own width, a wider bar was shrunk by exactly
                        // what the size added, and Small, Medium and Large looked the same (30/10/2026).
                        Rectangle {
                            id: barPreview
                            readonly property real u: overlayTab._sizeFactor
                            width: barRow.implicitWidth + 32 * u
                            height: 44 * u
                            radius: 16 * u
                            color: overlayTab._boxColor
                            border.color: overlayTab._oFrame
                            border.width: Math.max(1, 1.25 * u)
                            transformOrigin: Item.TopLeft
                            scale: Math.min(1, 1632 / Math.max(1, width * 1.2 / u))
                            x: (overlayScreen.width - width * scale) / 2
                            y: 24

                            Row {
                                id: barRow
                                anchors.centerIn: parent
                                spacing: 14 * barPreview.u

                                Rectangle {
                                    width: 9 * barPreview.u; height: width; radius: width / 2
                                    color: overlayTab._oOnline
                                    anchors.verticalCenter: parent.verticalCenter
                                }

                                Repeater {
                                    model: overlayTab.barOrder
                                    delegate: Row {
                                        id: barEntry
                                        readonly property int _di: modelData
                                        spacing: 14 * barPreview.u
                                        anchors.verticalCenter: parent.verticalCenter

                                        Rectangle {
                                            visible: index > 0
                                            width: Math.max(1, barPreview.u)
                                            height: 20 * barPreview.u
                                            color: "#30ffffff"
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        Item {
                                            id: barItem
                                            objectName: "barFigure " + _def.name
                                            width: barSegs.implicitWidth
                                            height: 30 * barPreview.u
                                            anchors.verticalCenter: parent.verticalCenter

                                            // As the card's items: landing on an entry brings the
                                            // whole strip into view.
                                            readonly property Item revealTarget: itemsStrip

                                            readonly property var _def: overlayTab.itemDefs[barEntry._di]
                                            readonly property bool _usable:
                                                overlayTab.barPartsFor(barEntry._di) !== null
                                            readonly property bool _on: _usable
                                                && (overlayTab._barMask & _def.bit) !== 0

                                            activeFocusOnTab: _usable
                                            onActiveFocusChanged: if (activeFocus) overlayTab.focusedDesc = _def.desc

                                            function _toggle() {
                                                if (!_usable) return
                                                overlayTab._setBarMask(_on ? (overlayTab._barMask & ~_def.bit)
                                                                           : (overlayTab._barMask | _def.bit))
                                            }

                                            Keys.onReturnPressed: function(event) { _toggle(); event.accepted = true }
                                            Keys.onEnterPressed:  function(event) { _toggle(); event.accepted = true }
                                            Keys.onSpacePressed:  function(event) { _toggle(); event.accepted = true }

                                            /*
                                             * The bar is a line, so it is walked as one (30/10/2026):
                                             * left and right move along its entries and stop at the
                                             * ends; up and down — in Settings the D-pad's Shift+Tab
                                             * and Tab — leave it for the rows above and whatever
                                             * follows, instead of stepping through every entry.
                                             */
                                            readonly property bool _barEntry: true
                                            function _along(forward) {
                                                var n = barItem.nextItemInFocusChain(forward)
                                                if (n && n._barEntry === true) n.forceActiveFocus(forward ? Qt.TabFocusReason
                                                                                                          : Qt.BacktabFocusReason)
                                            }
                                            function _leave(forward) {
                                                var n = barItem.nextItemInFocusChain(forward)
                                                for (var guard = 0; n && n._barEntry === true && guard < 64; guard++)
                                                    n = n.nextItemInFocusChain(forward)
                                                if (n) n.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
                                            }
                                            Keys.onLeftPressed:  function(event) { _along(false); event.accepted = true }
                                            Keys.onRightPressed: function(event) { _along(true);  event.accepted = true }
                                            // ⚠️ The pad's up is Key_Tab WITH Shift (a keyboard sends Key_Backtab).
                                            Keys.onTabPressed:     function(event) { _leave(!(event.modifiers & Qt.ShiftModifier)); event.accepted = true }
                                            Keys.onBacktabPressed: function(event) { _leave(false); event.accepted = true }

                                            HoverState {
                                                id: barHov
                                                enabled: barItem._usable
                                            }

                                            Rectangle {
                                                anchors.fill: parent
                                                anchors.margins: -4 * barPreview.u
                                                radius: 6 * barPreview.u
                                                visible: barHov.keyFocused
                                                color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.18)
                                                border.color: Theme.ink
                                                border.width: 1
                                            }

                                            Rectangle {
                                                anchors.fill: parent
                                                anchors.margins: -4 * barPreview.u
                                                radius: 6 * barPreview.u
                                                color: Qt.rgba(1, 1, 1, 0.05)
                                                opacity: barHov.active ? 1 : 0

                                                Behavior on opacity {
                                                    enabled: !Theme.reduceAnimations
                                                    NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
                                                }
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                enabled: barItem._usable
                                                onClicked: { barItem.forceActiveFocus(); barItem._toggle() }
                                            }

                                            Row {
                                                id: barSegs
                                                anchors.verticalCenter: parent.verticalCenter
                                                spacing: 14 * barPreview.u
                                                // As the card: off is faded; with no short form, fainter still.
                                                opacity: !barItem._usable ? 0.18 : barItem._on ? 1.0 : 0.28

                                                Repeater {
                                                    model: overlayTab.barPartsFor(barEntry._di) || [["Cadence", "card only", ""]]
                                                    delegate: Row {
                                                        spacing: 7 * barPreview.u
                                                        Text {
                                                            visible: modelData[0] !== ""
                                                            anchors.baseline: barVal.baseline
                                                            text: modelData[0]
                                                            color: overlayTab._oText3
                                                            font.family: overlayTab._sans
                                                            font.pixelSize: overlayTab._opx(13 * barPreview.u)
                                                            font.weight: Font.Medium
                                                        }
                                                        Text {
                                                            id: barVal
                                                            text: modelData[1]
                                                            color: overlayTab._oText
                                                            font.family: overlayTab._mono
                                                            font.pixelSize: overlayTab._opx(16 * barPreview.u)
                                                            font.weight: Font.Medium
                                                        }
                                                        Text {
                                                            visible: modelData[2] !== ""
                                                            anchors.baseline: barVal.baseline
                                                            text: modelData[2]
                                                            color: overlayTab._oText2
                                                            font.family: overlayTab._sans
                                                            font.pixelSize: overlayTab._opx(13 * barPreview.u)
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // ── The card (OverlayManager::buildCardSurface) ─────────────────
                        Rectangle {
                            id: statsCard
                            readonly property real u: overlayTab._sizeFactor
                            x: overlayTab._statsRight ? overlayScreen.width - width - 24 : 24
                            y: overlayScreen._bandTop
                            width: cardCol.width + 36 * u
                            height: cardCol.implicitHeight + 36 * u
                            // As the overlay draws it (drawBox): rounder since 9.0.0, the light edge
                            // back since 26/11/2026.
                            // A panel's corners (G8 D5, S52).
                            radius: 16 * u
                            color: overlayTab._boxColor
                            border.color: overlayTab._oFrame
                            border.width: Math.max(1, 1.25 * u)

                            Column {
                                id: cardCol
                                x: 18 * statsCard.u
                                y: 18 * statsCard.u
                                width: 330 * statsCard.u

                                Item {
                                    width: parent.width
                                    height: 26 * statsCard.u
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "Performance"
                                        color: overlayTab._oText2
                                        font.family: overlayTab._sans
                                        font.pixelSize: overlayTab._opx(13 * statsCard.u)
                                        font.weight: Font.DemiBold
                                    }
                                    Rectangle {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        height: 24 * statsCard.u
                                        width: chipRow.implicitWidth + 18 * statsCard.u
                                        radius: 8 * statsCard.u
                                        color: "transparent"
                                        border.color: "#30ffffff"
                                        border.width: Math.max(1, statsCard.u)
                                        Row {
                                            id: chipRow
                                            anchors.centerIn: parent
                                            spacing: 6 * statsCard.u
                                            Rectangle {
                                                width: 7 * statsCard.u; height: width; radius: width / 2
                                                color: overlayTab._oOnline
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                            Text {
                                                // The stream writes the host's name here.
                                                text: "Host"
                                                color: overlayTab._oText
                                                font.family: overlayTab._sans
                                                font.pixelSize: overlayTab._opx(13 * statsCard.u)
                                                font.weight: Font.Medium
                                            }
                                        }
                                    }
                                }

                                Repeater {
                                    model: overlayTab.cardSections
                                    delegate: Column {
                                        id: secCol
                                        width: cardCol.width
                                        readonly property var _sec: modelData

                                        Item { width: 1; height: 5 * statsCard.u }
                                        Rectangle { width: parent.width; height: Math.max(1, statsCard.u); color: overlayTab._oLine }
                                        Item {
                                            width: parent.width
                                            height: 30 * statsCard.u
                                            Text {
                                                anchors.verticalCenter: parent.verticalCenter
                                                anchors.verticalCenterOffset: 2 * statsCard.u
                                                text: secCol._sec.host === true
                                                      && (overlayTab._cardMask & StreamingPreferences.OI_HOST_METRICS)
                                                      ? "Host · StreamTweak" : secCol._sec.title
                                                color: overlayTab._oText3
                                                font.family: overlayTab._sans
                                                font.pixelSize: overlayTab._opx(13 * statsCard.u)
                                                font.weight: Font.Medium
                                            }
                                        }

                                        Repeater {
                                            model: secCol._sec.items
                                            delegate: Item {
                                                id: lineRow
                                                // Named for the capture tool's focus log (9.2.0).
                                                objectName: "cardLine " + _def.name
                                                width: secCol.width
                                                height: rowsCol.implicitHeight

                                                // Landing on any item should bring the whole box into
                                                // view, not just the one item: the point of the block is
                                                // that you see the shape change as you switch items on and
                                                // off. See contentFlick's handler.
                                                readonly property Item revealTarget: itemsStrip

                                                readonly property int _di: modelData
                                                readonly property var _def: overlayTab.itemDefs[_di]
                                                readonly property bool _on: (overlayTab._cardMask & _def.bit) !== 0

                                                activeFocusOnTab: true
                                                onActiveFocusChanged: if (activeFocus) overlayTab.focusedDesc = _def.desc

                                                function _toggle() {
                                                    overlayTab._setCardMask(_on ? (overlayTab._cardMask & ~_def.bit)
                                                                                : (overlayTab._cardMask | _def.bit))
                                                }

                                                Keys.onReturnPressed: function(event) { _toggle(); event.accepted = true }
                                                Keys.onEnterPressed:  function(event) { _toggle(); event.accepted = true }
                                                Keys.onSpacePressed:  function(event) { _toggle(); event.accepted = true }

                                                HoverState { id: lineHov }

                                                Rectangle {
                                                    anchors.fill: parent
                                                    anchors.margins: -4 * statsCard.u
                                                    radius: 6 * statsCard.u
                                                    visible: lineHov.keyFocused
                                                    color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.18)
                                                    border.color: Theme.ink
                                                    border.width: 1
                                                }

                                                // A row inside the preview box is a filled shape with no
                                                // border of its own, so the pointer washes it, the same way
                                                // a SegmentedSelector pill does.
                                                Rectangle {
                                                    anchors.fill: parent
                                                    anchors.margins: -4 * statsCard.u
                                                    radius: 6 * statsCard.u
                                                    color: Qt.rgba(1, 1, 1, 0.05)
                                                    opacity: lineHov.active ? 1 : 0

                                                    Behavior on opacity {
                                                        enabled: !Theme.reduceAnimations
                                                        NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
                                                    }
                                                }

                                                MouseArea {
                                                    anchors.fill: parent
                                                    // cursorShape belongs to HoverState now.
                                                    onClicked: { lineRow.forceActiveFocus(); lineRow._toggle() }
                                                }

                                                Column {
                                                    id: rowsCol
                                                    width: parent.width
                                                    // Off: the item faded, in place.
                                                    opacity: lineRow._on ? 1.0 : 0.28

                                                    Repeater {
                                                        model: overlayTab.rowsFor(lineRow._di)
                                                        delegate: Item {
                                                            width: rowsCol.width
                                                            height: 26 * statsCard.u
                                                            Text {
                                                                anchors.verticalCenter: parent.verticalCenter
                                                                text: modelData[0]
                                                                color: overlayTab._oText2
                                                                font.family: overlayTab._sans
                                                                font.pixelSize: overlayTab._opx(16 * statsCard.u)
                                                            }
                                                            Text {
                                                                anchors.right: parent.right
                                                                anchors.verticalCenter: parent.verticalCenter
                                                                text: modelData[1]
                                                                color: overlayTab._oText
                                                                font.family: overlayTab._mono
                                                                font.pixelSize: overlayTab._opx(16 * statsCard.u)
                                                                font.weight: Font.Medium
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        /*
                         * ── The Stream Settings panel (OverlayManager::buildPanelSurface) ──
                         *
                         * At the bottom centre, where it opens in the stream (8.3.0) — so the
                         * strip also shows that it never meets the card or the bar. A replica, not
                         * a control: resolution, frame rate, bitrate, HDR and pacing belong to Video
                         * and Network and are only read here, so the picture is the user's own. The
                         * tiles are deliberately not focusable — in this strip focus means "this is
                         * a switch", and none of these are.
                         *
                         * Always Medium, as in the stream: a control being operated keeps its size
                         * whatever someone picked for the readout above.
                         */
                        Rectangle {
                            id: panelCard

                            // ⚠️ The panel's own labels (s_PacingLabels in streamsettingsoverlay.cpp).
                            // Session forces the mode off without V-Sync.
                            readonly property string _pacing:
                                  !StreamingPreferences.enableVsync ? "Off"
                                : settingsScreen._vrrActive ? "On"
                                : StreamingPreferences.framePacingMode === StreamingPreferences.FP_OFF ? "Off"
                                :                                                                        "On"
                            readonly property int _maxKbps:
                                StreamingPreferences.getMaxBitrate(StreamingPreferences.videoCodecConfig)

                            // The same tiles the panel builds, in the same order, from the same
                            // preferences. Frame pacing is read-only without V-Sync or with VRR
                            // there, so it is here: greyed, a padlock, never the selection.
                            readonly property var _rows: [
                                { label: "Resolution",
                                  value: StreamingPreferences.width + "×" + StreamingPreferences.height,
                                  hint: "", locked: false, gauge: -1 },
                                { label: "Frame rate",
                                  value: StreamingPreferences.fps + " FPS",
                                  hint: "", locked: false, gauge: -1 },
                                { label: "Bitrate",
                                  value: Math.round(StreamingPreferences.bitrateKbps / 1000) + " Mbps",
                                  hint: "", locked: false,
                                  // From 5000 kbps, the panel's own lowest (kBitrateMinKbps).
                                  gauge: _maxKbps > 5000 ? (StreamingPreferences.bitrateKbps - 5000) / (_maxKbps - 5000) : -1 },
                                { label: "HDR",
                                  value: StreamingPreferences.enableHdr ? "On" : "Off",
                                  hint: "", locked: false, gauge: -1 },
                                { label: "Frame pacing",
                                  value: panelCard._pacing,
                                  hint: !StreamingPreferences.enableVsync ? "Locked · V-Sync off"
                                      : settingsScreen._vrrActive ? "Locked by VRR" : "",
                                  locked: !StreamingPreferences.enableVsync || settingsScreen._vrrActive, gauge: -1 },
                                // 8.4.0: the panel's sixth tile, last on the right (ROW_PADMOUSE).
                                { label: "Mouse control",
                                  value: StreamingPreferences.gamepadMouse ? "On" : "Off",
                                  hint: "Hold Start", locked: false, gauge: -1 }
                            ]

                            x: (overlayScreen.width - width) / 2
                            y: overlayScreen._panelTop
                            width: tilesRow.implicitWidth + 44
                            height: panelCol.implicitHeight + 44
                            radius: 24
                            color: "#f00f1519"
                            border.color: overlayTab._oFrame
                            border.width: 1.25

                            Column {
                                id: panelCol
                                x: 22
                                y: 22
                                spacing: 14

                                Item {
                                    width: tilesRow.implicitWidth
                                    height: 30
                                    Row {
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 12
                                        Text {
                                            id: panelTitle
                                            text: "Stream settings"
                                            color: overlayTab._oText
                                            font.family: overlayTab._sans
                                            font.pixelSize: 20
                                            font.weight: Font.DemiBold
                                        }
                                        Text {
                                            anchors.baseline: panelTitle.baseline
                                            text: "Applies to this stream"
                                            color: overlayTab._oText2
                                            font.family: overlayTab._sans
                                            font.pixelSize: 13
                                        }
                                    }
                                    // Where Save writes, in words only (S52); only a live session
                                    // knows a game or a host profile, so the preview says Global.
                                    Rectangle {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        height: 26
                                        width: targetText.implicitWidth + 22
                                        radius: 8
                                        color: "#12f3f7f8"
                                        border.color: "#42f3f7f8"
                                        border.width: 1
                                        Text {
                                            id: targetText
                                            anchors.centerIn: parent
                                            text: "Global"
                                            color: overlayTab._oText
                                            font.family: overlayTab._sans
                                            // ⚠️ An int: a decimal literal here fails the whole page.
                                            font.pixelSize: 13
                                            font.weight: Font.Medium
                                        }
                                    }
                                }

                                Row {
                                    id: tilesRow
                                    // 16: room for the focus line standing off the tile (S52).
                                    spacing: 16

                                    Repeater {
                                        model: panelCard._rows
                                        delegate: Rectangle {
                                            id: tile
                                            // The first tile is drawn as the selection, as the panel
                                            // opens on it.
                                            readonly property bool _sel: index === 0 && !modelData.locked
                                            width: 176
                                            height: 112
                                            radius: 12
                                            color: "#0af3f7f8"
                                            border.color: overlayTab._oLine
                                            border.width: 1

                                            // The cursor: the app's focus, a flat line standing off the
                                            // tile (FocusGlow: 2 thick, 3 away), nothing else in the accent.
                                            Rectangle {
                                                visible: tile._sel
                                                anchors.fill: parent
                                                anchors.margins: -5
                                                radius: tile.radius + 5
                                                color: "transparent"
                                                border.color: overlayTab._oAccent
                                                border.width: 2
                                            }

                                            Text {
                                                x: 14
                                                y: 12
                                                text: modelData.label
                                                color: tile._sel ? overlayTab._oText : overlayTab._oText3
                                                font.family: overlayTab._sans
                                                font.pixelSize: 13
                                                font.weight: Font.Medium
                                            }
                                            Rectangle {
                                                x: 12
                                                y: 38
                                                height: 34
                                                width: Math.min(parent.width - 24, tileValue.implicitWidth + 22)
                                                radius: 8
                                                color: modelData.locked ? "#0af3f7f8" : "#12f3f7f8"
                                                Text {
                                                    id: tileValue
                                                    anchors.centerIn: parent
                                                    text: modelData.value
                                                    color: modelData.locked ? overlayTab._oText3 : overlayTab._oText
                                                    font.family: overlayTab._mono
                                                    font.pixelSize: 16
                                                    font.weight: Font.Medium
                                                }
                                            }
                                            // The padlock of a read-only tile (OverlayManager's drawLock).
                                            Item {
                                                visible: modelData.locked
                                                x: parent.width - 25
                                                y: 11
                                                width: 12; height: 15
                                                Rectangle {
                                                    x: 2; y: 0.9
                                                    width: 8; height: 12
                                                    radius: 4
                                                    color: "transparent"
                                                    border.color: overlayTab._oText3
                                                    border.width: 2
                                                }
                                                Rectangle {
                                                    y: parent.height - 8.7
                                                    width: parent.width; height: 8.7
                                                    radius: 1.5
                                                    color: overlayTab._oText3
                                                }
                                            }
                                            Rectangle {
                                                visible: modelData.gauge >= 0
                                                x: 14
                                                y: parent.height - 13
                                                width: parent.width - 28
                                                height: 4
                                                radius: 2
                                                color: "#1ff3f7f8"
                                                Rectangle {
                                                    width: parent.width * Math.max(0, Math.min(1, modelData.gauge))
                                                    height: parent.height
                                                    radius: parent.radius
                                                    color: overlayTab._oAccent
                                                }
                                            }
                                            // With a gauge the words sit just above it, as in the panel.
                                            Text {
                                                visible: text !== ""
                                                x: 14
                                                y: modelData.gauge >= 0 ? 76 : parent.height - 30
                                                text: tile._sel ? "▲▼  " + (modelData.hint !== "" ? modelData.hint : "Change") : modelData.hint
                                                color: overlayTab._oText3
                                                font.family: overlayTab._sans
                                                font.pixelSize: 13
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    width: tilesRow.implicitWidth
                                    height: 1
                                    color: overlayTab._oLine
                                }

                                Item {
                                    width: tilesRow.implicitWidth
                                    height: 26
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "No changes"
                                        color: overlayTab._oText3
                                        font.family: overlayTab._sans
                                        font.pixelSize: 13
                                    }
                                    // The vendor button glyphs the panel paints for real. Both follow
                                    // the pad in use when the glyph set is Auto (the panel since
                                    // 30/10/2026: it used to fall back to Xbox).
                                    Row {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 20
                                        Repeater {
                                            model: [
                                                // The app's order, B last (G1 D8.1, S52).
                                                { key: "A", label: "Apply" },
                                                { key: "Y", label: "Save" },
                                                { key: "B", label: "Cancel" }
                                            ]
                                            delegate: Row {
                                                spacing: 7
                                                PadGlyph {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    buttonKey: modelData.key
                                                    size: 22
                                                }
                                                Text {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: modelData.label
                                                    color: overlayTab._oText
                                                    font.family: overlayTab._sans
                                                    font.pixelSize: 16
                                                    font.weight: Font.Medium
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        /*
                         * ── The Quick menu (OverlayManager::buildWheelSurface, 9.2.0) ──
                         *
                         * On the side away from the card's corner, as in the stream. Only shown:
                         * the eight commands are fixed (§122.3). Always Medium, like the panel.
                         * In the stream it is centred top to bottom and never up with the panel;
                         * here it stands in the card's band so the four fit one screen.
                         */
                        Rectangle {
                            id: menuPreview
                            // ⚠️ The same eight, in the same order, as k_Commands in
                            // streaming/video/quickmenuoverlay.cpp: a change there goes here too.
                            readonly property var _items: [
                                ["Task view", ["Win", "Tab"]], ["Switch window", ["Alt", "Tab"]],
                                ["Game Bar", ["Win", "G"]], ["Task Manager", ["Ctrl", "Shift", "Esc"]],
                                ["Close window", ["Alt", "F4"]], ["Fullscreen", ["Alt", "Enter"]],
                                ["Copy", ["Ctrl", "C"]], ["Paste", ["Ctrl", "V"]]
                            ]
                            readonly property real _ringR: 228
                            readonly property real _tileW: 152
                            readonly property real _tileH: 62
                            readonly property real _wheelH: 2 * _ringR + _tileH + 16
                            x: overlayTab._statsRight ? 24 : overlayScreen.width - width - 24
                            y: overlayScreen._bandTop
                            width: 2 * _ringR + _tileW + 16 + 44
                            // The stream adds its prompts under the wheel; the preview leaves them out.
                            height: 22 + 30 + 14 + _wheelH + 22
                            radius: 24
                            color: "#f00f1519"
                            border.color: overlayTab._oFrame
                            border.width: 1.25

                            component WheelKeys: Row {
                                property var keys: []
                                spacing: 4
                                Repeater {
                                    model: parent.keys
                                    delegate: Rectangle {
                                        height: 20
                                        width: Math.max(20, wkT.implicitWidth + 10)
                                        radius: 5
                                        color: "#12f3f7f8"
                                        border.color: "#2ef3f7f8"
                                        border.width: 1
                                        Text {
                                            id: wkT
                                            anchors.centerIn: parent
                                            text: modelData
                                            color: overlayTab._oText
                                            font.family: overlayTab._mono
                                            font.pixelSize: 12
                                        }
                                    }
                                }
                            }

                            Text {
                                x: 22; y: 22
                                height: 30
                                verticalAlignment: Text.AlignVCenter
                                text: "Quick menu"
                                color: overlayTab._oText
                                font.family: overlayTab._sans
                                font.pixelSize: 20
                                font.weight: Font.DemiBold
                            }

                            Item {
                                id: wheelArea
                                x: 22; y: 22 + 30 + 14
                                width: parent.width - 44
                                height: menuPreview._wheelH
                                readonly property real cx: width / 2
                                readonly property real cy: height / 2

                                Rectangle {
                                    x: wheelArea.cx - width / 2; y: wheelArea.cy - height / 2
                                    width: (menuPreview._ringR + 30) * 2; height: width; radius: width / 2
                                    color: "#08f3f7f8"
                                    border.color: overlayTab._oLine
                                    border.width: 1
                                }
                                Rectangle {
                                    x: wheelArea.cx - width / 2; y: wheelArea.cy - height / 2
                                    width: 176; height: width; radius: width / 2
                                    color: "#f50f1519"
                                    border.color: "#30ffffff"
                                    border.width: 1
                                    Column {
                                        anchors.centerIn: parent
                                        spacing: 10
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: menuPreview._items[0][0]
                                            color: overlayTab._oText
                                            font.family: overlayTab._sans
                                            font.pixelSize: 20
                                            font.weight: Font.DemiBold
                                        }
                                        WheelKeys { anchors.horizontalCenter: parent.horizontalCenter; keys: menuPreview._items[0][1] }
                                    }
                                }
                                Repeater {
                                    model: menuPreview._items
                                    delegate: Rectangle {
                                        readonly property real _a: index / menuPreview._items.length * 2 * Math.PI
                                        x: wheelArea.cx + Math.sin(_a) * menuPreview._ringR - width / 2
                                        y: wheelArea.cy - Math.cos(_a) * menuPreview._ringR - height / 2
                                        width: menuPreview._tileW
                                        height: menuPreview._tileH
                                        radius: 12
                                        color: "#fa141b20"
                                        border.color: overlayTab._oLine
                                        border.width: 1
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            y: 7
                                            height: 22
                                            verticalAlignment: Text.AlignVCenter
                                            text: modelData[0]
                                            color: index === 0 ? overlayTab._oText : overlayTab._oText2
                                            font.family: overlayTab._sans
                                            font.pixelSize: 16
                                            font.weight: index === 0 ? Font.DemiBold : Font.Medium
                                        }
                                        WheelKeys {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            y: parent.height - 9 - 20
                                            keys: modelData[1]
                                        }
                                        // The first one chosen, as the stream opens it: the focus line
                                        // outside the tile.
                                        Rectangle {
                                            visible: index === 0
                                            anchors.fill: parent
                                            anchors.margins: -4
                                            radius: 16
                                            color: "transparent"
                                            border.color: overlayTab._oAccent
                                            border.width: 2
                                        }
                                    }
                                }
                            }
                        }

                        // Each surface's pad shortcut, as Settings → Shortcuts has it now (§122.5).
                        component OverlayChip: Rectangle {
                            id: och
                            property Item target
                            property int action: -1
                            property string title: ""
                            property bool above: false
                            readonly property real _tw: target ? target.width * target.scale : 0
                            readonly property real _th: target ? target.height * target.scale : 0
                            x: target ? target.x + (_tw - width) / 2 : 0
                            y: target ? (above ? target.y - height - 16 : target.y + _th + 16) : 0
                            height: 48
                            width: ochRow.implicitWidth + 32
                            radius: 12
                            color: "#e60f1519"
                            border.color: overlayTab._oFrame
                            border.width: 1.25
                            Row {
                                id: ochRow
                                anchors.centerIn: parent
                                spacing: 12
                                ComboGlyphs {
                                    action: och.action
                                    size: 28
                                    offColor: overlayTab._oText2
                                    offPixelSize: 18
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: och.title
                                    color: overlayTab._oText
                                    font.family: overlayTab._sans
                                    font.pixelSize: 20
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                        OverlayChip { target: barPreview; action: ShortcutManager.PAD_BAR; title: qsTr("Bar") }
                        OverlayChip { target: statsCard; action: ShortcutManager.PAD_STATS; title: qsTr("Card") }
                        OverlayChip { target: menuPreview; action: ShortcutManager.PAD_QUICK_MENU; title: qsTr("Quick menu") }
                        OverlayChip { target: panelCard; action: ShortcutManager.PAD_STREAM_SETTINGS; title: qsTr("Stream settings"); above: true }
                    }
                }

            }
            // (The StreamTweak tab was here until 8.0.0. Its switch per host, the clipboard and
            // "Wait for the game to appear", the features and the download moved to the Setup tab of
            // each host's StreamTweak section — HostSectionScreen.qml — on 21/10/2026.)
            // ──────────────────────────────────────────────────────────────────
            //                              ABOUT TAB
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: aboutTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("about")
                spacing: settingsScreen._px(16)

                // StreamLight card — title + version + author on the left,
                // action buttons aligned to the right edge.
                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    id: aboutSlCard
                    implicitHeight: settingsScreen._px(76)

                    Row {
                        id: aboutSlInfo
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: settingsScreen._px(18)
                        spacing: settingsScreen._px(12)
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "StreamLight"
                            font.family: Theme.family
                            font.pixelSize: Theme.pxH2
                            font.bold: true
                            color: settingsScreen._text
                        }
                        // The version running here. ⚠️ Until 9.0.0 this label showed the latest
                        // release on GitHub, so a 9.0.0 build read "StreamLight v8.8.4" (review
                        // 26/11/2026): the release now goes in the byline, with its name.
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: SystemProperties.versionString
                            font.family: Theme.family
                            font.pixelSize: Theme.pxSmall
                            color: Theme.inkText
                        }
                        // The byline gives way to the reason while an update has failed: the
                        // button beside it only says "Retry", and this is where there is room.
                        //
                        // ⚠️ Capped at the room left before the buttons, and elided past it. The
                        // two Rows are anchored to opposite edges and know nothing of each other,
                        // and the update button makes the right one wider still — uncapped, a long
                        // reason ran underneath them.
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(0, Math.min(implicitWidth,
                                       aboutSlCard.width - aboutSlInfo.anchors.leftMargin - x
                                       - aboutSlActions.width - aboutSlActions.anchors.rightMargin
                                       - settingsScreen._px(16)))
                            elide: Text.ElideRight
                            text: AppUpdate.state === AppUpdate.Failed
                                  ? AppUpdate.failureReason
                                  : settingsScreen.streamLightLatest.length === 0
                                    ? qsTr("by FoggyBytes")
                                    : AppUpdate.updateAvailable
                                      ? qsTr("by FoggyBytes · %1 available").arg(settingsScreen.streamLightLatest)
                                      : qsTr("by FoggyBytes · latest release %1").arg(settingsScreen.streamLightLatest)
                            font.family: Theme.family
                            font.pixelSize: Theme.pxSmall
                            color: AppUpdate.state === AppUpdate.Failed
                                   ? Theme.danger : settingsScreen._textDim
                        }
                    }

                    Row {
                        id: aboutSlActions
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.rightMargin: settingsScreen._px(16)
                        spacing: settingsScreen._px(10)
                        // Only when a newer release exists. The rest of the flow lives on the same
                        // button: a percentage while downloading, "Install now" once the installer
                        // is verified, "Retry" after a failure. Installing is always this press,
                        // never the download ending — see "Two presses" in backend/appupdate.h.
                        //
                        // ⚠️ Never `enabled: false` while busy, even though pressing it then does
                        // nothing: a disabled item drops active focus, and the pad would be left
                        // on nothing. The guard is in onTriggered instead.
                        // AboutLinkButton with no url, not a MiniButton: the same shape, size and
                        // type as the three links beside it (Marcello, 14/09 — the MiniButton read
                        // as a different kind of control and sat shorter than its neighbours).
                        AboutLinkButton {
                            id: aboutSlUpdateBtn
                            visible: AppUpdate.updateAvailable
                            // Ready but held: installing quits the app, and something on Home — a
                            // wake, a link change, the question that puts a host's link back —
                            // would be left stranded. See AppUpdate::installBlocked.
                            readonly property bool _held: AppUpdate.state === AppUpdate.Ready
                                                       && AppUpdate.installBlocked
                            readonly property bool _busy: AppUpdate.state === AppUpdate.Downloading
                                                       || AppUpdate.state === AppUpdate.Launching
                                                       || _held
                            label: AppUpdate.state === AppUpdate.Downloading
                                   ? (AppUpdate.progress >= 0
                                      ? qsTr("Downloading %1%").arg(AppUpdate.progress)
                                      : qsTr("Downloading…"))
                                 : _held                                   ? qsTr("Finish on Home first")
                                 : AppUpdate.state === AppUpdate.Ready     ? qsTr("Install now")
                                 : AppUpdate.state === AppUpdate.Launching ? qsTr("Starting installer…")
                                 : AppUpdate.state === AppUpdate.Failed    ? qsTr("Retry")
                                 :                                           qsTr("Update now")
                            onTriggered: if (!_busy) AppUpdate.updateNow()
                            KeyNavigation.right: aboutSlGithubBtn
                            navDown: logsOpenBtn
                        }
                        AboutLinkButton {
                            id: aboutSlGithubBtn
                            label: qsTr("GitHub releases")
                            url:   "https://github.com/FoggyBytes/StreamLight/releases"
                            KeyNavigation.left:  aboutSlUpdateBtn.visible ? aboutSlUpdateBtn : null
                            KeyNavigation.right: aboutSlGplBtn
                            navDown: logsOpenBtn
                            navUpFrom: aboutSlUpdateBtn.visible ? aboutSlUpdateBtn : null
                        }
                        AboutLinkButton {
                            id: aboutSlGplBtn
                            label: qsTr("GPL v3")
                            url:   "https://www.gnu.org/licenses/gpl-3.0.html"
                            KeyNavigation.left:  aboutSlGithubBtn
                            KeyNavigation.right: aboutSlDonateBtn
                            navDown: logsOpenBtn
                            navUpFrom: aboutSlUpdateBtn.visible ? aboutSlUpdateBtn : aboutSlGithubBtn
                        }
                        AboutLinkButton {
                            id: aboutSlDonateBtn
                            label: qsTr("Donate")
                            url:   "https://ko-fi.com/foggybytes"
                            KeyNavigation.left: aboutSlGplBtn
                            navDown: logsOpenBtn
                            navUpFrom: aboutSlUpdateBtn.visible ? aboutSlUpdateBtn : aboutSlGithubBtn
                        }
                    }
                }

                // Logs, crash dumps and the cover cache (6.5.0). Here and not in a tab of its own:
                // whoever is asked for a log in an issue comes looking where the version is, and the
                // nine tabs stay nine (option A of the mockup, Marcello, 06/10/2026). One folder for
                // logs and dumps because the crash handler writes beside the log (Path::getLogDir).
                // Every figure is read on demand: LogsAndCache.refresh() when the tab opens and after
                // each action here.
                Rectangle {
                    id: aboutFilesCard
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: aboutFilesCol.implicitHeight + settingsScreen._px(32)

                    property string logsResult: ""
                    property string coversResult: ""
                    property bool chooserOpen: false
                    // The folder logs went to when this visit to About began. Picking it again
                    // is a return to where you started, not a change, so it clears the notice
                    // instead of announcing a move (Marcello, 06/10/2026).
                    property string startLogDir: ""

                    function applyLogDirResult(result) {
                        logsResult = LogsAndCache.logDir === startLogDir ? "" : result
                    }

                    Column {
                        id: aboutFilesCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: settingsScreen._px(16)
                        anchors.leftMargin: settingsScreen._px(18)
                        spacing: settingsScreen._px(10)

                        // ── Logs & crash dumps ─────────────────────────────────────────
                        Item {
                            width: parent.width
                            implicitHeight: Math.max(logsTitle.implicitHeight, logsSummary.implicitHeight)
                            Label {
                                id: logsTitle
                                anchors.left: parent.left
                                text: qsTr("Logs & crash dumps")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall     // S41: a section title, as the other tabs' (G5 D6)
                                font.bold: true
                                color: settingsScreen._textMut
                            }
                            Label {
                                id: logsSummary
                                anchors.right: parent.right
                                anchors.baseline: logsTitle.baseline
                                text: LogsAndCache.logSummary
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall
                                color: settingsScreen._textDim
                            }
                        }
                        FolderPath { path: LogsAndCache.logDir }
                        Row {
                            spacing: settingsScreen._px(10)
                            AboutLinkButton {
                                id: logsOpenBtn
                                label: qsTr("Open folder")
                                KeyNavigation.right: logsClearBtn
                                navUp: aboutSlUpdateBtn.visible ? aboutSlUpdateBtn : aboutSlGithubBtn
                                navDown: aboutFilesCard.chooserOpen ? folderChoices.itemAt(0) : coversOpenBtn
                                onTriggered: LogsAndCache.openLogFolder()
                            }
                            AboutLinkButton {
                                id: logsClearBtn
                                label: qsTr("Clear logs")
                                KeyNavigation.left: logsOpenBtn
                                KeyNavigation.right: logsChangeBtn
                                navUp: aboutSlUpdateBtn.visible ? aboutSlUpdateBtn : aboutSlGithubBtn
                                navDown: aboutFilesCard.chooserOpen ? folderChoices.itemAt(0) : coversOpenBtn
                                onTriggered: {
                                    if (LogsAndCache.hasOldLogs) clearLogsDialog.open()
                                    else aboutFilesCard.logsResult = qsTr("Nothing to remove · the current log is kept")
                                }
                            }
                            AboutLinkButton {
                                id: logsChangeBtn
                                label: aboutFilesCard.chooserOpen ? qsTr("Close") : qsTr("Change folder")
                                KeyNavigation.left: logsClearBtn
                                navUp: aboutSlUpdateBtn.visible ? aboutSlUpdateBtn : aboutSlGithubBtn
                                navDown: aboutFilesCard.chooserOpen ? folderChoices.itemAt(0) : coversOpenBtn
                                onTriggered: aboutFilesCard.chooserOpen = !aboutFilesCard.chooserOpen
                            }
                        }
                        // The folder list. Three fixed places a pad can pick, and "Other folder…",
                        // which opens the Windows folder picker (mouse and keyboard only).
                        Column {
                            width: parent.width
                            visible: aboutFilesCard.chooserOpen
                            spacing: settingsScreen._px(6)
                            Repeater {
                                id: folderChoices
                                model: [
                                    { choice: 0, label: qsTr("Temporary folder (default)") },
                                    { choice: 1, label: qsTr("Documents") },
                                    { choice: 2, label: qsTr("StreamLight app data") },
                                    { choice: 3, label: qsTr("Other folder…") }
                                ]
                                delegate: FolderChoice {
                                    required property var modelData
                                    width: parent.width
                                    label: modelData.label
                                    // ⚠️ choicePath() is a call, and a binding on a call alone is
                                    // never re-run: reading logDir (which notifies) is what makes
                                    // a newly picked custom folder show up at once.
                                    path: {
                                        LogsAndCache.logDir
                                        const p = LogsAndCache.choicePath(modelData.choice)
                                        return modelData.choice === 3 && p.length === 0 ? qsTr("Pick a folder") : p
                                    }
                                    selected: LogsAndCache.logDirChoice === modelData.choice
                                    onPicked: {
                                        if (modelData.choice === 3) {
                                            logFolderDialog.open()
                                        } else {
                                            aboutFilesCard.applyLogDirResult(LogsAndCache.setLogDirChoice(modelData.choice))
                                        }
                                    }
                                }
                            }
                        }
                        Label {
                            width: parent.width
                            visible: text.length > 0
                            text: aboutFilesCard.logsResult
                            wrapMode: Text.Wrap
                            font.family: Theme.family
                            font.pixelSize: Theme.pxSmall
                            color: Theme.inkText
                        }

                        Rectangle { width: parent.width; height: 1; color: settingsScreen._border }

                        // ── Cover cache ────────────────────────────────────────────────
                        Item {
                            width: parent.width
                            implicitHeight: Math.max(coversTitle.implicitHeight, coversSummary.implicitHeight)
                            Label {
                                id: coversTitle
                                anchors.left: parent.left
                                text: qsTr("Cover cache")
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall     // S41: a section title, as the other tabs' (G5 D6)
                                font.bold: true
                                color: settingsScreen._textMut
                            }
                            Label {
                                id: coversSummary
                                anchors.right: parent.right
                                anchors.baseline: coversTitle.baseline
                                text: LogsAndCache.coverSummary
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall
                                color: settingsScreen._textDim
                            }
                        }
                        FolderPath { path: LogsAndCache.coverDir }
                        Row {
                            spacing: settingsScreen._px(10)
                            AboutLinkButton {
                                id: coversOpenBtn
                                label: qsTr("Open folder")
                                KeyNavigation.right: coversClearBtn
                                navUp: aboutFilesCard.chooserOpen ? folderChoices.itemAt(folderChoices.count - 1) : logsOpenBtn
                                navLast: true
                                onTriggered: LogsAndCache.openCoverFolder()
                            }
                            AboutLinkButton {
                                id: coversClearBtn
                                label: qsTr("Clear cache")
                                KeyNavigation.left: coversOpenBtn
                                navUp: aboutFilesCard.chooserOpen ? folderChoices.itemAt(folderChoices.count - 1) : logsOpenBtn
                                navLast: true
                                onTriggered: {
                                    if (LogsAndCache.hasCovers) clearCoversDialog.open()
                                    else aboutFilesCard.coversResult = qsTr("The cache is already empty")
                                }
                            }
                        }
                        Label {
                            width: parent.width
                            visible: text.length > 0
                            text: aboutFilesCard.coversResult
                            wrapMode: Text.Wrap
                            font.family: Theme.family
                            font.pixelSize: Theme.pxSmall
                            color: Theme.inkText
                        }
                    }
                }

                // What's new (7.0.0): the last card of About, under the folders (Marcello, 08/10/2026).
                // The changelog of this major release, from X.0.0 up to the
                // version running, newest first — read from the changelog.txt built into the app
                // (SystemProperties.changelogForCurrentMajor). It is long on purpose: the right
                // stick and the wheel scroll the page over it, without moving the focus.
                Rectangle {
                    id: aboutWhatsNewCard
                    readonly property var entries: SystemProperties.changelogForCurrentMajor()
                    visible: entries.length > 0
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: whatsNewCol.implicitHeight + settingsScreen._px(32)

                    Column {
                        id: whatsNewCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: settingsScreen._px(16)
                        anchors.leftMargin: settingsScreen._px(18)
                        spacing: settingsScreen._px(14)

                        Row {
                            spacing: settingsScreen._px(8)
                            Label {
                                text: {
                                    var v = SystemProperties.versionString.split(".")
                                    return qsTr("What's new in %1").arg(v[0] + "." + (v.length > 1 ? v[1] : "0"))
                                }
                                font.family: Theme.family
                                font.pixelSize: Theme.pxSmall     // S41: a section title, as the other tabs' (G5 D6)
                                font.bold: true
                                color: settingsScreen._textMut
                            }
                            NewBadge { since: "7.0.0"; anchors.verticalCenter: parent.verticalCenter }
                        }

                        Repeater {
                            model: aboutWhatsNewCard.entries
                            delegate: Column {
                                id: entryCol
                                width: whatsNewCol.width
                                spacing: settingsScreen._px(8)
                                readonly property var entry: modelData

                                Label {
                                    width: parent.width
                                    text: entryCol.entry.version
                                          + (entryCol.entry.name.length > 0 ? "  ·  " + entryCol.entry.name : "")
                                          + "  ·  " + entryCol.entry.date
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                    color: Theme.inkText
                                    wrapMode: Text.WordWrap
                                }
                                Label {
                                    width: parent.width
                                    visible: text.length > 0
                                    text: entryCol.entry.intro
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                    color: settingsScreen._textDim
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: entryCol.entry.sections
                                    delegate: Column {
                                        id: sectionCol
                                        width: entryCol.width
                                        spacing: settingsScreen._px(4)
                                        readonly property var section: modelData
                                        Label {
                                            text: sectionCol.section.title
                                            topPadding: settingsScreen._px(4)
                                            font.family: Theme.family
                                            font.pixelSize: Theme.pxCaption
                                            font.bold: true
                                            font.letterSpacing: settingsScreen._u * 1.2
                                            color: settingsScreen._textMut
                                        }
                                        Repeater {
                                            model: sectionCol.section.items
                                            delegate: Label {
                                                width: sectionCol.width
                                                leftPadding: settingsScreen._px(14)
                                                textFormat: Text.StyledText
                                                // The lead in the text colour, the rest a step quieter —
                                                // the changelog's own "lead — detail" shape.
                                                text: "• " + (modelData.lead.length > 0
                                                              ? "<b>" + _esc(modelData.lead) + "</b> — " : "")
                                                      + "<font color='" + settingsScreen._textDim + "'>"
                                                      + _esc(modelData.text) + "</font>"
                                                function _esc(t) { return t.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
                                                font.family: Theme.family
                                                font.pixelSize: Theme.pxSmall
                                                color: settingsScreen._text
                                                wrapMode: Text.WordWrap
                                                onLinkActivated: function(link) { Qt.openUrlExternally(link) }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Settings can open straight onto About (the update chip), and then the tab is
                // born visible and onVisibleChanged never fires for this visit.
                Component.onCompleted: if (visible) aboutFilesCard.startLogDir = LogsAndCache.logDir

                onVisibleChanged: {
                    if (visible) {
                        LogsAndCache.refresh()
                        aboutFilesCard.startLogDir = LogsAndCache.logDir
                    } else {
                        // A result belongs to the visit it answered
                        aboutFilesCard.logsResult = ""
                        aboutFilesCard.coversResult = ""
                        aboutFilesCard.chooserOpen = false
                    }
                }

                // The StreamTweak card that used to sit here now lives in its own tab, where
                // it can say what the app is for instead of only what version it is at.
            }

            // ──────────────────────────────────────────────────────────────────
            //                            SHORTCUTS TAB
            // ──────────────────────────────────────────────────────────────────
            Column {
                id: shortcutsTab
                anchors.left: parent.left
                anchors.right: parent.right
                visible: tabBar.currentIndex === settingsScreen._ti("shortcuts")
                spacing: settingsScreen._px(16)

                property var kbModel: ShortcutManager.keyboardModel()
                property var padModel: ShortcutManager.gamepadModel()

                Connections {
                    target: ShortcutManager
                    function onShortcutsChanged() {
                        /*
                         * New models mean new rows: every button below is destroyed and made
                         * again. The one holding the focus (Reset) or waiting to get it
                         * back when the capture dialog closes (_focusBeforePopup, after Save)
                         * went with them, and the pad was left with nothing to drive. So note
                         * which button it was, and hand its place to the one that replaces it.
                         */
                        var held = shortcutsTab._slotOf(settingsScreen.Window.activeFocusItem)
                        var pending = shortcutsTab._slotOf(settingsScreen._focusBeforePopup)
                        shortcutsTab.kbModel = ShortcutManager.keyboardModel()
                        shortcutsTab.padModel = ShortcutManager.gamepadModel()
                        if (pending) {
                            settingsScreen._focusBeforePopup = shortcutsTab._buttonFor(pending)
                        }
                        if (held) {
                            settingsScreen._refocus(shortcutsTab._buttonFor(held))
                        }
                    }
                }

                // Which row button an item is, as { pad, action, slot } — null for anything else.
                function _slotOf(item) {
                    return (item && item.shortcutSlot)
                        ? { pad: item.padRow, action: item.rowAction, slot: item.shortcutSlot }
                        : null
                }
                // The button now standing in that place. A disabled one cannot take the focus, so
                // the row's Rebind does.
                function _buttonFor(k) {
                    var rep = k.pad ? padComboRepeater : kbComboRepeater
                    for (var i = 0; i < rep.count; i++) {
                        var d = rep.itemAt(i)
                        if (d && d.rd.action === k.action) {
                            var b = d.control(k.slot)
                            return (b && b.enabled) ? b : d.control("rebind")
                        }
                    }
                    return null
                }

                /*
                 * 9.1.0 — an Off/On per shortcut (from PR #61, whose Clear button it replaces). Off
                 * stops the shortcut and keeps its combination, drawn at 0.4. Quit and Pause are the
                 * way out of a stream: ShortcutManager refuses to turn off the second of the two on
                 * the same device, and the card's rule line says why for a few seconds.
                 */
                property bool _padExitWarn: false
                property bool _kbExitWarn: false
                Timer { id: padExitWarnTimer; interval: 4000; onTriggered: shortcutsTab._padExitWarn = false }
                Timer { id: kbExitWarnTimer;  interval: 4000; onTriggered: shortcutsTab._kbExitWarn = false }
                readonly property string _exitWarnText: qsTr("Quit or Pause stays on · it's the way out of a stream")
                function _setEnabled(pad, action, v) {
                    var ok = pad ? ShortcutManager.setGamepadEnabled(action, v)
                                 : ShortcutManager.setKeyboardEnabled(action, v)
                    if (ok) return
                    if (pad) { _padExitWarn = true; padExitWarnTimer.restart() }
                    else     { _kbExitWarn = true;  kbExitWarnTimer.restart() }
                }

                component KeyCap: Rectangle {
                    property string text: ""
                    width: kcl.implicitWidth + settingsScreen._px(16)
                    height: settingsScreen._px(28)
                    radius: settingsScreen._px(6)
                    color: Theme.cardHigh
                    border.color: Theme.lineHigh
                    border.width: 1
                    Label {
                        id: kcl
                        anchors.centerIn: parent
                        text: parent.text
                        color: Theme.text
                        font.family: Theme.family
                        font.pixelSize: Theme.pxCaption
                        font.bold: true
                    }
                }

                // Styled to match the standalone "Custom" pill button (PillButton):
                // same container, geometry and colours.
                // S36 (08/12/2026, variant A): Rebind and Reset are the app's one button (DialogButton,
                // G8 D1) — they were a hand-made copy of the old PillButton. Same API as before.
                component MiniButton: DialogButton {
                    // Centred on the row: since 9.1.0 the Off/On beside it is taller than a button.
                    anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                    property string label: ""
                    // Which button of which row this is, so the focus can find its successor
                    // when the rows are rebuilt (onShortcutsChanged).
                    property string shortcutSlot: ""
                    property int rowAction: -1
                    property bool padRow: false
                    signal triggered()
                    text: label
                    onActivated: triggered()
                }

                // ── GAMEPAD ───────────────────────────────────────────────────
                Label {
                    text: qsTr("Controller")
                    // S36 (G5 D6): in sentence case, as Video's (S33).
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family; font.pixelSize: Theme.pxSmall; font.bold: true
                    color: settingsScreen._textMut; leftPadding: settingsScreen._px(18)
                    topPadding: settingsScreen._px(12); z: 1     // 9.0.0: inside its card's glass
                }
                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: padCol.implicitHeight + settingsScreen._px(8)
                    Column {
                        id: padCol
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.top: parent.top; anchors.topMargin: settingsScreen._px(4)
                        spacing: 0
                        // Bind rules for gamepad combos.
                        Item {
                            width: padCol.width
                            implicitHeight: padRules.implicitHeight + settingsScreen._px(20)
                            Label {
                                id: padRules
                                anchors.left: parent.left; anchors.right: parent.right
                                anchors.leftMargin: settingsScreen._px(16); anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                text: shortcutsTab._padExitWarn ? shortcutsTab._exitWarnText
                                                                : qsTr("At least 3 buttons, one of Start, Select, LB, RB")
                                wrapMode: Text.WordWrap
                                font.family: Theme.family; font.pixelSize: Theme.pxSmall
                                color: shortcutsTab._padExitWarn ? Theme.danger : settingsScreen._textDim
                            }
                            RowSeparator {
                                anchors.bottom: parent.bottom
                            }
                        }
                        Repeater {
                            id: padComboRepeater
                            model: shortcutsTab.padModel
                            delegate: Item {
                                width: padCol.width
                                height: settingsScreen._px(rd.follows === true ? 64 : 56)
                                property var rd: modelData
                                // Where focus lands on entering the tab (focusFirstControl).
                                readonly property Item firstControl: padRebindBtn
                                function control(slot) {
                                    return slot === "reset" ? padResetBtn
                                         : slot === "toggle" ? padOnOff : padRebindBtn
                                }
                                Column {
                                    anchors.left: parent.left; anchors.leftMargin: settingsScreen._px(16)
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width * 0.40
                                    spacing: settingsScreen._px(2)
                                    Label {
                                        width: parent.width
                                        text: rd.name
                                        elide: Text.ElideRight
                                        font.family: Theme.family; font.pixelSize: Theme.pxBody
                                        color: settingsScreen._text
                                    }
                                    // 9.2.0 (§122.5): the Card and the Quick menu take the D-pad
                                    // towards the Card's corner and the other way, until rebound.
                                    Label {
                                        visible: rd.follows === true
                                        width: parent.width
                                        text: qsTr("Follows the Card's corner · Settings → Overlay")
                                        elide: Text.ElideRight
                                        font.family: Theme.family; font.pixelSize: Theme.pxSmall
                                        color: settingsScreen._textDim
                                    }
                                }
                                Row {
                                    anchors.right: parent.right; anchors.rightMargin: settingsScreen._px(16)
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: settingsScreen._px(6)
                                    Row {
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: settingsScreen._px(6)
                                        opacity: rd.enabled ? 1 : 0.4     // Off: kept, not in use
                                        Repeater {
                                            model: rd.buttons
                                            // 26 = the status bar's face-button size, so a combo
                                            // shown here and a prompt shown there are the same button
                                            // at the same size.
                                            delegate: PadGlyph {
                                                buttonKey: modelData.key
                                                label: modelData.label
                                                // PadGlyph derives everything from `size`, so this is
                                                // the one number that has to scale — the glyph sits
                                                // beside a label that now does.
                                                size: settingsScreen._px(26)
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                        }
                                    }
                                    Item { width: settingsScreen._px(8); height: 1 }
                                    MiniButton {
                                        id: padRebindBtn
                                        shortcutSlot: "rebind"; rowAction: rd.action; padRow: true
                                        label: qsTr("Rebind")
                                        onTriggered: padCaptureDialog.openFor(rd.action, rd.name, rd.mask)
                                    }
                                    MiniButton {
                                        id: padResetBtn
                                        shortcutSlot: "reset"; rowAction: rd.action; padRow: true
                                        label: qsTr("Reset")
                                        onTriggered: ShortcutManager.resetGamepad(rd.action)
                                    }
                                    Item { width: settingsScreen._px(8); height: 1 }
                                    OnOffSelector {
                                        id: padOnOff
                                        property string shortcutSlot: "toggle"
                                        property int rowAction: rd.action
                                        property bool padRow: true
                                        anchors.verticalCenter: parent.verticalCenter
                                        checked: rd.enabled
                                        onToggled: function(v) { shortcutsTab._setEnabled(true, rd.action, v) }
                                    }
                                }
                                RowSeparator {
                                    anchors.bottom: parent.bottom
                                    visible: index < shortcutsTab.padModel.length - 1
                                }
                            }
                        }
                    }
                }

                // ── KEYBOARD ──────────────────────────────────────────────────
                Label {
                    text: qsTr("Keyboard")
                    // S36 (G5 D6): in sentence case, as Video's (S33).
                    objectName: "sectionTitle"
                    height: implicitHeight - settingsScreen._px(10)
                    font.family: Theme.family; font.pixelSize: Theme.pxSmall; font.bold: true
                    color: settingsScreen._textMut; leftPadding: settingsScreen._px(18)
                    topPadding: settingsScreen._px(12); z: 1     // 9.0.0: inside its card's glass
                }
                Rectangle {
                    width: parent.width
                    color: "transparent"
                    radius: settingsScreen._px(8)
                    // 9.0.0: the card is glass, its section title inside it (SettingsCardGlass).
                    SettingsCardGlass {}
                    implicitHeight: kbCol.implicitHeight + settingsScreen._px(8)
                    Column {
                        id: kbCol
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.top: parent.top; anchors.topMargin: settingsScreen._px(4)
                        spacing: 0
                        // Bind rules for keyboard combos.
                        Item {
                            width: kbCol.width
                            implicitHeight: kbRules.implicitHeight + settingsScreen._px(20)
                            Label {
                                id: kbRules
                                anchors.left: parent.left; anchors.right: parent.right
                                anchors.leftMargin: settingsScreen._px(16); anchors.rightMargin: settingsScreen._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                text: shortcutsTab._kbExitWarn ? shortcutsTab._exitWarnText
                                                               : qsTr("At least two of Ctrl, Alt, Shift and one key")
                                wrapMode: Text.WordWrap
                                font.family: Theme.family; font.pixelSize: Theme.pxSmall
                                color: shortcutsTab._kbExitWarn ? Theme.danger : settingsScreen._textDim
                            }
                            RowSeparator {
                                anchors.bottom: parent.bottom
                            }
                        }
                        Repeater {
                            id: kbComboRepeater
                            model: shortcutsTab.kbModel
                            delegate: Item {
                                width: kbCol.width
                                height: settingsScreen._px(56)
                                property var rd: modelData
                                function control(slot) {
                                    return slot === "reset" ? kbResetBtn
                                         : slot === "toggle" ? kbOnOff : kbRebindBtn
                                }
                                Label {
                                    anchors.left: parent.left; anchors.leftMargin: settingsScreen._px(16)
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width * 0.42
                                    text: rd.name
                                    elide: Text.ElideRight
                                    font.family: Theme.family; font.pixelSize: Theme.pxBody
                                    color: settingsScreen._text
                                }
                                Row {
                                    anchors.right: parent.right; anchors.rightMargin: settingsScreen._px(16)
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: settingsScreen._px(7)
                                    Row {
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: settingsScreen._px(7)
                                        opacity: rd.enabled ? 1 : 0.4     // Off: kept, not in use
                                        Repeater {
                                            model: ShortcutManager.modifierLabel(rd.modifiers).split(" + ").concat([rd.label])
                                            delegate: KeyCap { text: modelData }
                                        }
                                    }
                                    Item { width: settingsScreen._px(8); height: 1 }
                                    MiniButton {
                                        id: kbRebindBtn
                                        shortcutSlot: "rebind"; rowAction: rd.action
                                        label: qsTr("Rebind")
                                        onTriggered: {
                                            kbCaptureDialog.openFor(rd.action, rd.name)
                                        }
                                    }
                                    MiniButton {
                                        id: kbResetBtn
                                        shortcutSlot: "reset"; rowAction: rd.action
                                        label: qsTr("Reset")
                                        onTriggered: ShortcutManager.resetKeyboard(rd.action)
                                    }
                                    Item { width: settingsScreen._px(8); height: 1 }
                                    OnOffSelector {
                                        id: kbOnOff
                                        property string shortcutSlot: "toggle"
                                        property int rowAction: rd.action
                                        property bool padRow: false
                                        anchors.verticalCenter: parent.verticalCenter
                                        checked: rd.enabled
                                        onToggled: function(v) { shortcutsTab._setEnabled(false, rd.action, v) }
                                    }
                                }
                                RowSeparator {
                                    anchors.bottom: parent.bottom
                                    visible: index < shortcutsTab.kbModel.length - 1
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    EdgeFade { view: contentFlick }

    // Shown after the user enables "Auto-start Tailscale". A restart is required
    // because Tailscale is launched once at StreamLight startup; toggling the
    // preference at runtime does not retroactively spawn it. Yes → restart now;
    // No → preference is still saved, takes effect at the next manual launch.
    NavigableMessageDialog {
        id: tailscaleRestartDialog
        appShell: settingsScreen.appShell
        headerText: qsTr("Restart StreamLight")
        text: qsTr("Tailscale starts in the background with StreamLight")
        standardButtons: Dialog.Yes | Dialog.No
        acceptText: qsTr("Restart")
        rejectText: qsTr("Later")
        onAccepted: SystemProperties.restartApplication()
    }

    // Shown after GUI mode changes. Same reason as the Tailscale one above: the
    // window's mode is decided when it is built, so switching between Windowed,
    // Maximized and Fullscreen takes effect on the next launch and nowhere else.
    // Without this the setting looks broken — it moves, and nothing happens.
    // No → the choice is still saved, and applies whenever the app is next started.
    NavigableMessageDialog {
        id: uiModeRestartDialog
        appShell: settingsScreen.appShell
        headerText: qsTr("Restart StreamLight")
        text: qsTr("The window mode changes when StreamLight starts")
        standardButtons: Dialog.Yes | Dialog.No
        acceptText: qsTr("Restart")
        rejectText: qsTr("Later")
        onAccepted: SystemProperties.restartApplication()
    }

    // Shown after the user disables "Auto-start Tailscale". The currently
    // running Tailscale instance is intentionally NOT killed — if the user
    // started it manually or in a previous StreamLight session, killing it
    // would be surprising. The toggle only affects future StreamLight launches.
    // Shown when PyroWave is picked as the video codec (6.4.0). Every frame is coded on its
    // own, which is where its low latency comes from, and also why it needs several times
    // the bandwidth of the other codecs: a clean picture takes hundreds of Mbps, so it only
    // makes sense on a wired network. Hosts that cannot encode it fall back to H.264.
    NavigableMessageDialog {
        id: pyroWaveNoticeDialog
        // S33 (G7): the title says the one thing to know, the line under it the two facts; the bar is
        // the popup's (G1 D6.2).
        headerText: qsTr("PyroWave needs a wired network")
        text: qsTr("Hundreds of Mbps for a clean picture: raise the bitrate · only Vibeshine and Vibepollo hosts stream it, the others use H.264")
        standardButtons: Dialog.Ok
        appShell: settingsScreen.appShell
    }

    // About → Logs & crash dumps / Cover cache (6.5.0): a confirmation before deleting, by
    // Marcello's choice. The result is written under the button that asked.
    NavigableMessageDialog {
        id: clearLogsDialog
        headerText: qsTr("Clear logs")
        text: qsTr("The logs and crash dumps in this folder go · the current log stays")
        standardButtons: Dialog.Yes | Dialog.No
        acceptText: qsTr("Clear")
        rejectText: qsTr("Cancel")
        appShell: settingsScreen.appShell
        onAccepted: aboutFilesCard.logsResult = LogsAndCache.clearLogs()
    }

    NavigableMessageDialog {
        id: clearCoversDialog
        headerText: qsTr("Clear cover cache")
        text: qsTr("The downloaded covers and game pictures go · they download again when shown")
        standardButtons: Dialog.Yes | Dialog.No
        acceptText: qsTr("Clear")
        rejectText: qsTr("Cancel")
        appShell: settingsScreen.appShell
        onAccepted: aboutFilesCard.coversResult = LogsAndCache.clearCoverCache()
    }

    // "Other folder…" in the log-folder list. The Windows picker: mouse and keyboard only, which
    // is why the three fixed places come first in the list.
    QD.FolderDialog {
        id: logFolderDialog
        title: qsTr("Folder for logs and crash dumps")
        onAccepted: aboutFilesCard.applyLogDirResult(LogsAndCache.setLogDirChoice(3, selectedFolder.toString()))
    }

    NavigableMessageDialog {
        id: tailscaleStopNoticeDialog
        appShell: settingsScreen.appShell
        headerText: qsTr("Tailscale keeps running")
        text: qsTr("Until you close it or restart this device · StreamLight no longer starts it")
        standardButtons: Dialog.Ok
        acceptText: qsTr("Close")
    }

    // Capture dialogs for the Shortcuts tab. Persist via ShortcutManager, which
    // emits shortcutsChanged so the rows refresh immediately.
    ShortcutCaptureDialog {
        id: kbCaptureDialog
        appShell: settingsScreen.appShell
        onCaptured: function(action, modifiers, sdlKey, sdlScan, label) {
            ShortcutManager.setKeyboardBinding(action, modifiers, sdlKey, sdlScan, label)
        }
    }
    GamepadCaptureDialog {
        id: padCaptureDialog
        appShell: settingsScreen.appShell
        onCaptured: function(action, mask) {
            ShortcutManager.setGamepadBinding(action, mask)
        }
    }

    // Reusable styled link button — opens `url` in the system browser / shell.
    // With no `url` it emits `triggered` instead, so an action (the self-update button) wears
    // exactly the same shape as the links beside it rather than a look of its own.
    component AboutLinkButton: Button {
        id: btn
        property string label: ""
        property string url: ""
        /*
         * About's buttons stand in ROWS (7.0.0, 09/10/2026). Left and right move along a row
         * (KeyNavigation), up and down between rows — and in Settings the D-pad's up and down
         * arrive as Shift+Tab and Tab, which on their own walk the buttons one by one: from
         * Logs to Cover cache took three presses of down, through the row's other buttons.
         * navDown / navUp say where Tab / Shift+Tab go instead; navLast keeps Tab here on the
         * last row. Unset, the focus chain decides, as before.
         */
        property Item navDown: null
        property Item navUp: null
        // Up as if from this row's first button: whatever comes before it in the chain.
        property Item navUpFrom: null
        property bool navLast: false
        function _down(event) {
            if (btn.navDown && btn.navDown.visible) { btn.navDown.forceActiveFocus(Qt.TabFocusReason); event.accepted = true }
            else event.accepted = btn.navLast
        }
        function _up(event) {
            var up = btn.navUp && btn.navUp.visible ? btn.navUp
                   : btn.navUpFrom ? btn.navUpFrom.nextItemInFocusChain(false) : null
            if (up) { up.forceActiveFocus(Qt.BacktabFocusReason); event.accepted = true }
            else event.accepted = false
        }
        // ⚠️ The pad's up is Key_Tab WITH Shift (a keyboard sends Key_Backtab), and lands here.
        Keys.onTabPressed:     function(event) { if ((event.modifiers & Qt.ShiftModifier)) btn._up(event); else btn._down(event) }
        Keys.onBacktabPressed: function(event) { btn._up(event) }
        signal triggered()
        function _activate() {
            if (url.length > 0) Qt.openUrlExternally(url)
            else                triggered()
        }
        text: label
        activeFocusOnTab: true
        onClicked: _activate()
        Keys.onReturnPressed: _activate()
        Keys.onEnterPressed:  _activate()
        Keys.onSpacePressed:  _activate()

        HoverState { id: hov }
        PressBounce { id: press; down: btn.down }

        // Kept as a name because three bindings below read it. The rule itself now lives in
        // HoverState, next to the hover half it has to stay the opposite of.
        readonly property bool _keyFocused: hov.keyFocused

        // S41 (08/12/2026, Marcello): the app's one button (G8 D1) — drawn as DialogButton is, 40
        // high, Medium; this component keeps only its row navigation and the link it may open.
        // About, the TV tab and Steam artwork use it.
        background: Item {
            implicitWidth: Math.max(Math.round(120 * Theme.k), btn.contentItem.implicitWidth + Math.round(48 * Theme.k))
            implicitHeight: Math.round(40 * Theme.k)
            readonly property real radius: Math.round(8 * Theme.k)
            opacity: btn.enabled ? 1.0 : 0.4
            ReliefFill {
                anchors.fill: parent
                radius: parent.radius
                u: Theme.uiScale
                hot: btn.enabled && btn._keyFocused
                hue: Theme.accentFill
                hovered: hov.active
            }
            Behavior on scale {
                enabled: !Theme.reduceAnimations
                NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
            }
            scale: press.scale
        }
        contentItem: Label {
            text: btn.label
            color: btn.enabled ? Theme.text : Theme.offline
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
            font.weight: Font.Medium
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    // A folder as text (6.5.0, About → Logs & crash dumps / Cover cache): the mono face, on the
    // raised card colour, and elided in the middle so the drive and the last folder both stay.
    component FolderPath: Rectangle {
        property string path: ""
        width: parent ? parent.width : 0
        implicitHeight: pathLabel.implicitHeight + settingsScreen._px(14)
        radius: settingsScreen._px(6)
        // A wash, no grey line (25/11/2026, the audit of plan phase 3; it was Theme.cardHigh under
        // Theme.line).
        color: Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
        Label {
            id: pathLabel
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: settingsScreen._px(10)
            anchors.rightMargin: settingsScreen._px(10)
            text: parent.path
            elide: Text.ElideMiddle
            font.family: Theme.monoFamily
            font.pixelSize: Theme.pxCaption
            color: settingsScreen._textDim
        }
    }

    // One entry of the log-folder list: what it is and where it points. Selected = accent
    // outline at rest; focus = the thick accent outline every button here uses.
    component FolderChoice: Button {
        id: choiceBtn
        property string label: ""
        property string path: ""
        property bool selected: false
        signal picked()
        activeFocusOnTab: true
        onClicked: picked()
        Keys.onReturnPressed: picked()
        Keys.onEnterPressed:  picked()
        Keys.onSpacePressed:  picked()

        HoverState { id: choiceHov }

        // 9.0.0 (25/11/2026): the app's own glass (ReliefFill) — no grey line at rest, no shadow, the neon focus.
        background: Item {
            implicitHeight: settingsScreen._px(48)
            ReliefFill {
                anchors.fill: parent
                radius: settingsScreen._px(8)
                hot: choiceHov.keyFocused
                hovered: choiceHov.active
                selected: choiceBtn.selected
                visible: choiceHov.keyFocused || choiceBtn.selected || choiceHov.active
            }
        }
        contentItem: Column {
            spacing: settingsScreen._px(2)
            leftPadding: settingsScreen._px(4)
            Label {
                width: parent.width - parent.leftPadding
                text: choiceBtn.label
                elide: Text.ElideRight
                color: settingsScreen._text
                font.family: Theme.family
                font.pixelSize: Theme.pxSmall
                font.bold: choiceBtn.selected
            }
            Label {
                width: parent.width - parent.leftPadding
                text: choiceBtn.path
                elide: Text.ElideMiddle
                color: settingsScreen._textDim
                font.family: Theme.monoFamily
                font.pixelSize: Theme.pxCaption
            }
        }
    }
}
