import QtQuick 2.12
import QtQuick.Controls 2.2
import QtQuick.Effects

import Theme 1.0
import SdlGamepadKeyNavigation 1.0
import StreamingPreferences 1.0
import InputHints 1.0

/*
 * The stage — one host, on Home.
 *
 * ⚠️⚠️ 9.0.0 «Copertina» (plan phase 1, docs/mockups/vetro/HomeCopertinaMockup.qml; decisions of
 * 23/11/2026 in the plan): there is no card any more. ⚠️ Since «A · Quadro» (25/11/2026,
 * HomeTesseraMockup.qml) this item's place is a TILE: AppShell's HomeBackdrop fills it with the
 * host's picture or Nebbia, rounded and shadowed, and the theme's ground runs around it (brand,
 * host pill, clock, status bar). This file draws what stands inside the tile:
 *
 *   • CONTINUE, on the left, straight on the background — the game to get back into: its logo
 *     (phase 4, GameArt) or, without one, the name large, its cover beside it, one line of facts, and
 *     Play (or Resume while the host streams). Beside it Desktop (9.3.0), which connects to
 *     the host's desktop without the library; alone, in Play's place, with no last game.
 *   • the DOCK, a glass panel along the bottom — the host: name, active profile with LT/RT, state,
 *     the next launch's settings, the link, Tailscale, the addresses; on the right Open (or Wake,
 *     Unlock, Pair), Profiles, StreamTweak, Options.
 *   • "Add a host" (the last host tab, or no host at all): a slab of glass in the middle.
 *
 * Every state of 8.8.4's card is here, with its words (plan §9.4). The dock is the dark glass and its
 * words the stage* tones, in both themes and on picture or Nebbia alike (_onTile).
 *
 * This file still draws and nothing else: every value arrives as a property, every button leaves
 * as `activated(kind)`; HomeScreen keeps the machinery. What lives here is where the pad's focus
 * is inside the stage: `actionIndex` walks the dock's buttons (0 … actions.length - 1), and
 * actions.length is Continue's button. Up/Down move between the two (moveVertical), and the focus
 * starts on Play / Resume when there is one (resetFocus) — Marcello, 23/11/2026.
 */
Item {
    id: stage

    // ── The host ─────────────────────────────────────────────────────────────
    property string hostName: ""
    property bool   online: false
    property bool   paired: false
    property bool   statusUnknown: false
    property bool   wakeable: false
    // At its lock screen, from StreamTweak's LOCKSTATE (7.0.0, #35): the first button reads
    // Unlock and starts the PIN pad, and the host page is not opened.
    property bool   locked: false
    // Put to sleep by this client and not polled until Wake (6.2.0).
    property bool   asleep: false
    // 8.0.0: the streaming server's name while a Library Sync and restart has it down, else "".
    property string serverRestart: ""
    readonly property bool _restarting: !online && serverRestart.length > 0
    property bool   hasTailscale: false
    property string gpuModel: ""

    property int    profileCount: 0
    property int    activeProfileSlot: -1
    property string activeProfileName: ""
    readonly property bool _hasProfiles: !addMode && profileCount >= 1

    // The active profile's override map — the badges show the EFFECTIVE settings (§40).
    property var streamOverride: ({})

    // 8.7.1 (#53): what the profile list drops from (HomeScreen.openProfileList).
    readonly property Item profileAnchor: profileBadge

    readonly property int  _effW:       (streamOverride && streamOverride.width   !== undefined) ? streamOverride.width   : StreamingPreferences.width
    readonly property int  _effH:       (streamOverride && streamOverride.height  !== undefined) ? streamOverride.height  : StreamingPreferences.height
    readonly property int  _effFps:     (streamOverride && streamOverride.fps     !== undefined) ? streamOverride.fps     : StreamingPreferences.fps
    readonly property int  _effBitrate: (streamOverride && streamOverride.bitrate !== undefined) ? streamOverride.bitrate : StreamingPreferences.bitrateKbps
    readonly property bool _effHdr:     (streamOverride && streamOverride.hdr     !== undefined) ? streamOverride.hdr     : StreamingPreferences.enableHdr
    readonly property int  _effCodec:   (streamOverride && streamOverride.codec   !== undefined) ? streamOverride.codec   : StreamingPreferences.videoCodecConfig
    readonly property int  _effAudio:   (streamOverride && streamOverride.audio   !== undefined) ? streamOverride.audio   : StreamingPreferences.audioConfig

    // Same wording as the host page, deliberately: a host has to read the same on both.
    function _codecLabel(c) { return c === 1 ? "H.264" : c === 2 ? "HEVC" : c === 4 ? "AV1" : c === 5 ? "PyroWave" : qsTr("Auto codec") }
    function _audioLabel(a) { return a === 1 ? "5.1" : a === 2 ? "7.1" : qsTr("Stereo") }
    function _resLabel() {
        var w = stage._effW, h = stage._effH
        if (w === 3840 && h === 2160) return "4K"
        if (w === 2560 && h === 1440) return "1440p"
        if (w === 1920 && h === 1080) return "1080p"
        if (w === 1280 && h === 720)  return "720p"
        return w + "×" + h
    }

    // "" (unknown) | none | authorized | pending | denied | open
    property string authState: ""

    // 8.0.0: why StreamTweak's button cannot open; "" = it can.
    property string streamTweakReason: ""

    // Link speed, already formatted by the caller — the stage never parses.
    property string hostLinkText: ""
    // How this device reaches the host (NETINFO "via", StreamTweak 10.5.0): ethernet · wifi ·
    // tailscale · other · "" (an older host). Picks the link badge's icon.
    property string hostLinkVia: ""
    property bool   willSwitchLink: false
    property string linkSwitchText: ""
    property bool   cantSwitchLink: false
    property bool   linkChanging: false
    property string linkChangeText: ""
    property string linkChangeLabel: qsTr("Matching")
    property bool   justReady: false
    property string justReadyText: qsTr("Ready")

    // ⚠️ 9.0.0 «A · Quadro» (25/11/2026): Continue and the dock stand inside the TILE — this item's
    // own place, which AppShell's HomeBackdrop fills with the host's picture or Nebbia in medium
    // tones, dark in both themes. So the dock is always the dark glass and its words the stage's,
    // picture or not; only "Add a host" stands on the theme's ground, in the theme's colours.
    readonly property bool _onTile: !addMode
    readonly property real tileRadius: _px(19)
    // Changing host slides the content INSIDE the tile, which stays put (HomeScreen._slideStage).
    property real slideX: 0

    // ── Last played (5.7.0) and now streaming (6.0.0) ────────────────────────
    // What THIS client last played on this host, from a local record; and what the host streams
    // right now, which takes Continue's place — see HostStage in 8.8.4 for the long story.
    property var lastPlayed: ({})
    readonly property bool _hasLastPlayed:
        !addMode && lastPlayed && lastPlayed.name !== undefined && lastPlayed.name !== ""
    property var runningApp: ({})
    // The Continue game's logo ("file:///…" from GameArt), "" while there is none. HomeScreen
    // asks for it and passes it in (phase 4).
    property string gameLogo: ""
    readonly property bool _hasRunning:
        !addMode && runningApp && runningApp.name !== undefined && runningApp.name !== ""
    readonly property bool _hasPanel: _hasRunning || _hasLastPlayed

    // ── Desktop (9.3.0, «Accanto», docs/mockups/desktop) ─────────────────────
    // The host lists a Desktop entry. Not while it streams: the server runs one app at a time, so
    // Resume stands alone.
    property bool hasDesktop: false
    readonly property bool _desktopShown: !addMode && hasDesktop && !_hasRunning

    // ── "Add a host" mode ────────────────────────────────────────────────────
    property bool addMode: false
    property bool discovering: false

    // ── Focus ────────────────────────────────────────────────────────────────
    property bool zoneActive: false
    property int  actionIndex: 0
    property bool pointerMode: false

    signal activated(string kind)

    // ── Scale ────────────────────────────────────────────────────────────────
    // The same rule as 8.8.4 and AppsScreen: width over 1330, capped by the height (#43), times
    // the user's Interface scale. The mockup's 1920 px figures are multiplied by 0.693 below.
    readonly property real _u: Theme.uiScale      // the one scale of the grammar (G5 D1)
    function _px(n) { return Math.round(n * _u) }

    // ── Colours ──────────────────────────────────────────────────────────────
    // Inside the tile: the stage's words on the dark glass. Continue: always StageText, light with a
    // shadow (§9.6 rule 2). The theme's only on "Add a host"'s slab, which stands on the ground.
    readonly property color _onBg:        _onTile ? Theme.stageText    : Theme.text
    readonly property color _onBg2:       _onTile ? Theme.stageText2   : Theme.text2
    readonly property color _onBgWarning: _onTile ? Theme.stageWarning : Theme.warning
    readonly property color _onBgOnline:  _onTile ? Theme.stageOnline  : Theme.online
    readonly property color _onBgDanger:  _onTile ? Theme.stageDanger  : Theme.danger
    readonly property color _onBgOffline: _onTile ? Theme.stageOffline : Theme.offline
    readonly property color _onBgInk:     _onTile ? Theme.accent       : Theme.inkText

    // ── The actions ──────────────────────────────────────────────────────────
    // Built from the host's state, so the first button always says the true next step. A is not
    // in the data: it activates what has the focus, and its glyph is drawn on that button only.
    readonly property var actions: {
        if (addMode) {
            return [
                { kind: "addHost", label: qsTr("Add a host"), danger: false, disabled: false },
                { kind: "refresh", label: qsTr("Refresh"),    danger: false, disabled: false }
            ]
        }

        var list = []
        if (statusUnknown)
            list.push({ kind: "open", label: qsTr("Open"), danger: false, disabled: true })
        else if (online && paired && locked)
            list.push({ kind: "unlock", label: qsTr("Unlock"), danger: false, disabled: false })
        else if (online && paired)
            list.push({ kind: "open", label: qsTr("Open"), danger: false, disabled: false })
        else if (online)
            list.push({ kind: "pair", label: qsTr("Pair"), danger: false, disabled: false })
        else if (_restarting)    // not Wake: the PC is on, only its server is restarting
            list.push({ kind: "open", label: qsTr("Open"), danger: false, disabled: true })
        else if (wakeable)
            list.push({ kind: "wake", label: qsTr("Wake"), danger: false, disabled: false })
        else
            list.push({ kind: "open", label: qsTr("Open"), danger: false, disabled: true })

        list.push({ kind: "profiles", label: qsTr("Profiles"), danger: false, disabled: false })
        list.push({ kind: "streamtweak", mark: true, label: qsTr("StreamTweak"), danger: false,
                    disabled: streamTweakReason.length > 0, reason: streamTweakReason,
                    since: "8.0.0" })
        list.push({ kind: "options",  label: qsTr("Options"),  danger: false, disabled: false })
        return list
    }

    // Continue's button is actions.length. Reachable when it can act or is greyed with a reason
    // to be there: a running session, or a last game still on the host.
    readonly property bool _panelActionReachable: _hasRunning
        || (_hasLastPlayed && lastPlayed.available !== false)
    // (The row of recent covers under Continue went on 01/12/2026, Marcello: Continue is the last
    // game only.)
    readonly property string _panelActionKind: _hasRunning ? "resume" : "continue"
    readonly property bool _hostReady: online && paired && !statusUnknown && !linkChanging
    readonly property bool _panelActionEnabled: _panelActionReachable && _hostReady
    readonly property bool _onContinue: actionIndex === actions.length
    // On the game in progress: X stops it (G1, X is the focused entry's other action; 9.5.0).
    readonly property bool canStop: _onContinue && _hasRunning && _hostReady
    // Desktop's place is always the one after Continue's, drawn or not.
    readonly property int  _desktopIndex: actions.length + 1
    readonly property bool _onDesktop: actionIndex === _desktopIndex
    // The focus starts on Desktop when it is alone — not on a host known to be off, whose first
    // step is Wake.
    readonly property bool _desktopFirst: _desktopShown && !_panelActionReachable
                                          && (statusUnknown || (online && paired))
    // S1 (01/12/2026): the profile chip is a stop of the focus too, left of the first button — A on
    // it opens the profile list (G1 D2.1). Its index is -1.
    readonly property bool _onChip: actionIndex === -1
    // What A does now, for the status bar (G1 D8.2: A always, with its verb).
    readonly property string focusedLabel:
          _onChip ? qsTr("Profile list")
        : _onContinue ? (_hasRunning ? qsTr("Resume") : qsTr("Play"))
        : _onDesktop ? qsTr("Desktop")
        : (actionIndex >= 0 && actionIndex < actions.length ? actions[actionIndex].label : "")

    // The focused button went away (a stream started or ended, Last played switched off): the focus
    // starts again.
    readonly property bool _focusValid: actionIndex < actions.length
                                        || (_onContinue && _panelActionReachable)
                                        || (_onDesktop && _desktopShown)
    // ⚠️ Looked at again when it runs: moving from one of the two to the other makes this false for an
    // instant, between the two bindings it reads.
    on_FocusValidChanged: if (!_focusValid) Qt.callLater(_checkFocus)
    function _checkFocus() { if (!_focusValid) resetFocus() }

    // Where the focus starts: see resetFocus().
    // The dock itself: Options → Background stands on it, flush with its right edge (10/12/2026).
    readonly property Item dockPanel: dock

    // The dock's button for an action kind ("options"): Options opens as a menu anchored to it
    // (26/11/2026, plan §10.6).
    function actionButton(kind) {
        for (var i = 0; i < actionRep.count; i++)
            if (stage.actions[i] && stage.actions[i].kind === kind) return actionRep.itemAt(i)
        return null
    }

    // Play / Resume when there is one, Desktop when it is alone, else the first button.
    function resetFocus() {
        actionIndex = _panelActionReachable ? actions.length
                    : _desktopFirst         ? _desktopIndex : 0
    }
    // A new host: the focus starts again where it starts. Later, once every property of the new
    // host is in: the name can change before its state does.
    onHostNameChanged: Qt.callLater(resetFocus)
    onAddModeChanged: Qt.callLater(resetFocus)
    // Continue usually arrives after the host (the play record and the app list are read later): when
    // it does and the focus has not moved off the first button yet, it starts on Play (G1 D9.1).
    on_PanelActionReachableChanged: if (_panelActionReachable && (actionIndex === 0 || _onDesktop)) resetFocus()
    // Desktop alone on a host that turns out to be off: back to the dock, on Wake.
    on_DesktopFirstChanged: if (!_desktopFirst && _onDesktop && !_panelActionReachable) resetFocus()
    Component.onCompleted: resetFocus()

    // ←→ inside the dock, and between Play and Desktop above it. Returns false at the ends.
    function moveAction(dir) {
        if (_onChip) {
            if (dir < 0) return false
            actionIndex = 0
            return true
        }
        if (actionIndex === 0 && dir < 0 && _hasProfiles) {
            actionIndex = -1
            return true
        }
        if (_onContinue) {
            if (dir < 0 || !_desktopShown) return false
            actionIndex = _desktopIndex
            return true
        }
        if (_onDesktop) {
            if (dir > 0 || !_panelActionReachable) return false
            actionIndex = actions.length
            return true
        }
        var next = actionIndex + dir
        if (next < 0 || next >= actions.length) return false
        actionIndex = next
        return true
    }

    // ↑↓ between Continue and Desktop (above) and the dock. False when there is nowhere to go inside the
    // stage, so HomeScreen moves to the host pill (up) or stays (down).
    function moveVertical(dir) {
        if (dir < 0) {
            if (_onContinue || _onDesktop) return false
            if (!_panelActionReachable && !_desktopShown) return false
            actionIndex = _panelActionReachable ? actions.length : _desktopIndex
            return true
        }
        if (_onContinue || _onDesktop) { actionIndex = 0; return true }
        return false
    }

    // Fires the focused action. The link gate lives HERE: `enabled: false` stops the mouse only.
    function activateFocused() {
        if (_onChip) { stage.activated("profileList"); return }
        if (linkChanging) return
        if (_panelActionReachable && _onContinue) {
            if (!_panelActionEnabled) return
            stage.activated(_panelActionKind)
            return
        }
        if (_onDesktop) {
            if (_desktopShown && _hostReady) stage.activated("desktop")
            return
        }
        if (actionIndex < 0 || actionIndex >= actions.length) return
        var a = actions[actionIndex]
        if (a.disabled) return
        stage.activated(a.kind)
    }

    // ── Derived text ─────────────────────────────────────────────────────────
    readonly property string _stateLabel:
          statusUnknown          ? qsTr("Checking")
        : online && paired       ? qsTr("Online")
        : online                 ? qsTr("Reachable")
        : _restarting            ? qsTr("Restarting")
        : asleep                 ? qsTr("Asleep")
        :                          qsTr("Offline")

    readonly property color _stateColor:
          statusUnknown          ? _onBg2
        : online && paired       ? _onBgOnline
        : online                 ? _onBgWarning
        : _restarting            ? _onBgWarning
        :                          _onBgOffline

    readonly property color _authColor:
          authState === "authorized" ? _onBgInk
        : authState === "pending"    ? _onBgWarning
        :                              _onBgDanger

    readonly property string _subLine: {
        if (addMode)
            return discovering ? qsTr("Searching your local network…")
                               : qsTr("Automatic discovery is off — add the host by address")
        // ⚠️ What follows the state, never the state again: the status line reads «_stateLabel · _subLine»
        // (Marcello, 08/12/2026: «Offline · Offline» on the SER9).
        return statusUnknown    ? ""
             // Nothing after «Online» when it is ready (Marcello, 04/12/2026: «Ready to stream» said it twice).
             : online && paired ? ""
             : online           ? qsTr("Not paired yet")
             : _restarting      ? qsTr("%1 · back in about a minute").arg(serverRestart)
             : asleep           ? qsTr("Wake it to use it")
             : wakeable         ? qsTr("Can be woken up")
             :                    ""
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Pieces
    // ═════════════════════════════════════════════════════════════════════════
    // One button, «Rilievo» (PulsantiVetro9Mockup.qml). `index` = its place in the focus order.
    component StageButton: Item {
        id: sb
        property string label: ""
        property bool   mark: false
        property bool   disabled: false
        property bool   danger: false
        property int    index: 0
        property string since: ""
        property bool   onPicture: stage._onTile
        // Straight on the picture, with no dock under it (Play, Desktop): its word gets
        // StageText's shadow, or it fades on a light picture (9.3.0).
        property bool   bare: false
        signal clicked()

        readonly property bool _focused: stage.zoneActive && stage.actionIndex === index && !stage.pointerMode
        readonly property bool _hovered: sbMouse.containsMouse && stage.pointerMode
        readonly property color _fg: onPicture ? Theme.stageText : Theme.text

        // The page's main actions: the 56 button of the grammar (G8 D1), radius 8, every button of the
        // dock as wide as the widest needs and never under 208 (S1, 01/12/2026).
        height: Math.round(56 * Theme.k)
        // StreamTweak's button is its icon alone (Marcello, 01/12/2026), with room for the A glyph
        // as on the other buttons; the others never under 208.
        width: sb.mark ? sbBadge.width + sbContent.spacing + Math.round(40 * Theme.k) + Math.round(48 * Theme.k)
             : Math.max(Math.round(208 * Theme.k),
                        sbBadge.width + sbContent.spacing + sbLabel.implicitWidth + Math.round(48 * Theme.k))
        // StreamTweak's state, on its icon (Marcello, 01/12/2026): in colour when StreamTweak is
        // enabled on this host, in greys when it is not. The button itself is an ordinary one.
        property int streamTweakState: 0     // 1 enabled · 2 not enabled · 0 not StreamTweak's
        opacity: disabled ? 0.4 : 1.0

        Accessible.role: Accessible.Button
        Accessible.name: label

        // A press dips it (G3 D4); the focus does not move it (G1: it jumps, nothing grows).
        scale: Theme.reduceAnimations ? 1.0 : sbMouse.pressed ? 0.96 : 1.0
        Behavior on scale {
            enabled: !Theme.reduceAnimations
            NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
        }

        ReliefFill {
            anchors.fill: parent
            radius: Math.round(8 * Theme.k)
            u: stage._u
            onPicture: sb.onPicture
            hot: sb._focused
            hue: sb.danger ? (sb.onPicture ? Theme.stageDanger : Theme.danger)
                           : (sb.onPicture ? Theme.accent : Theme.accentFill)
            hovered: sb._hovered
        }

        NewBadge {
            onPicture: sb.onPicture
            since: sb.since
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.top
            anchors.bottomMargin: stage._px(6)
        }

        Row {
            id: sbContent
            anchors.centerIn: parent
            spacing: stage._px(8)

            // The A glyph on the focused button only — vendor and device in hand, as in 8.8.4.
            Rectangle {
                id: sbBadge
                readonly property bool   _padMode: InputHints.padActive
                readonly property string _padSet: SdlGamepadKeyNavigation.controllerType
                readonly property string _padLetter:
                    _padSet === "ps"     ? "✕"
                  : _padSet === "switch" ? "B"
                  :                        "A"
                readonly property string _letter:
                    !sb._focused ? "" : (_padMode ? _padLetter : qsTr("Enter"))
                anchors.verticalCenter: parent.verticalCenter
                // ⚠️ Always laid out, invisible when not focused, and of a fixed width (Home C,
                // 26/11/2026): the glyph used to appear with the focus and push the whole row.
                visible: _letter.length > 0
                width: _padMode ? stage._px(22) : stage._px(46)
                height: stage._px(22)
                radius: _padMode ? width / 2 : stage._px(6)
                color: Qt.rgba(sb._fg.r, sb._fg.g, sb._fg.b, 0.15)
                Text {
                    id: sbBadgeText
                    anchors.centerIn: parent
                    text: sbBadge._letter
                    color: sb._fg
                    font.family: Theme.family
                    font.pixelSize: stage._px(Theme.fontSmall * 0.9)
                    font.weight: Font.Bold
                }
            }

            Image {
                anchors.verticalCenter: parent.verticalCenter
                visible: sb.mark
                width: Math.round(40 * Theme.k)
                height: Math.round(40 * Theme.k)
                source: sb.mark ? "qrc:/res/streamtweak_logo.png" : ""
                sourceSize.width: 128
                sourceSize.height: 128
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
                // Greys when StreamTweak is not enabled on this host.
                layer.enabled: sb.streamTweakState === 2
                layer.effect: MultiEffect { saturation: -1.0 }
            }

            StageText {
                id: sbLabel
                shadow: sb.bare
                anchors.verticalCenter: parent.verticalCenter
                visible: !sb.mark          // the icon alone on StreamTweak's button
                // Medium always: a bolder focus changed the width. (StreamTweak's button is its icon
                // alone again since 01/12/2026, Marcello's choice; the label stays for accessibility.)
                text: sb.label
                color: sb._fg
                font.pixelSize: Theme.pxTitle
                font.weight: Font.Medium
            }
        }

        MouseArea {
            id: sbMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: sb.disabled ? Qt.ArrowCursor : Qt.PointingHandCursor
            onClicked: { if (!sb.disabled) sb.clicked() }
        }
    }

    // A small glass chip of the dock: a word, with a dot or a tick before it.
    // The dock's badge, in its own file since S21 (03/12/2026) so the host page's header draws the same.
    component DockChip: DockBadge { onPicture: stage._onTile }

    // ═════════════════════════════════════════════════════════════════════════
    // The tile — Continue and the dock, cut to the tile and slid on a host change
    // ═════════════════════════════════════════════════════════════════════════
    // The tile itself (picture or Nebbia, corners, shadow) is HomeBackdrop's, drawn by AppShell
    // under the page; this only cuts what slides to its edges, so the next host's dock never runs
    // past them. Rectangular: everything inside keeps clear of the rounded corners.
    Item {
        id: tileClip
        anchors.fill: parent
        visible: !stage.addMode
        clip: true

        Item {
            id: tileContent
            anchors.fill: parent
            transform: Translate { x: stage.slideX }

            // ═════════════════════════════════════════════════════════════════════════
            // Continue — on the background, left
            // ═════════════════════════════════════════════════════════════════════════
            Column {
                id: continueBlock
                // Only with something to show (Marcello, 25/11/2026): before the first game on a host
                // there is Desktop alone, no placeholder line.
                visible: !stage.addMode && (stage._hasPanel || stage._desktopShown)
                x: stage._px(42)     // the mockup's 60 at 1920
                width: Math.min(stage._px(640), stage.width * 0.6)
                // Centred in the room above the dock.
                y: Math.max(0, (dock.y - height) / 2 - stage._px(10))
                spacing: stage._px(14)

                // Only «Streaming now» stands over the game (Marcello, 03/12/2026): the «Continue» that
                // stood there for the last game played is gone — Play says it.
                Row {
                    visible: stage._hasRunning
                    spacing: stage._px(8)
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: stage._px(8); height: width; radius: width / 2
                        color: Theme.accent
                    }
                    StageText {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Streaming now")
                        secondary: true
                        font.pixelSize: Theme.pxSmall          // G5 D6: no spaced capitals
                    }
                }

                Row {
                    spacing: stage._px(22)

                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: continueBlock.width
                        spacing: stage._px(12)

                        // Desktop alone stands where it stands beside Play: the room of the logo
                        // and of the line of facts, kept.
                        Item {
                            visible: !stage._hasPanel
                            width: 1
                            height: continueLogo.height + parent.spacing + continueFacts.implicitHeight
                        }

                        // The game's logo (phase 4: GameArt, from StreamTweak or Steam), or its name, large,
                        // until the logo has arrived — or when there is none (Marcello, 01/12/2026). No
                        // cover beside it since 01/12/2026: the logo alone.
                        Image {
                            id: continueLogo
                            width: parent.width
                            height: Math.round(120 * Theme.k)
                            visible: stage.gameLogo !== "" && status === Image.Ready
                            source: stage.gameLogo
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            horizontalAlignment: Image.AlignLeft
                            verticalAlignment: Image.AlignVCenter
                            // Twice the drawn size, at most: a logo_2x is 1280 px wide.
                            sourceSize.width: Math.round(width * 2)
                            smooth: true
                            mipmap: true
                            // The same shadow as the words on the background (StageText), so a dark
                            // logo still stands off a dark picture.
                            layer.enabled: visible
                            layer.effect: MultiEffect {
                                shadowEnabled: true
                                shadowColor: "#000000"
                                shadowOpacity: 0.55
                                shadowBlur: 0.6
                                shadowVerticalOffset: Math.max(1, Math.round(2 * Theme.uiScale))
                                shadowHorizontalOffset: 0
                            }
                        }

                        StageText {
                            visible: stage._hasPanel && !continueLogo.visible
                            width: parent.width
                            textFormat: Text.PlainText
                            text: stage._hasRunning ? stage.runningApp.name
                                                    : (stage.lastPlayed.name !== undefined ? stage.lastPlayed.name : "")
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            font.pixelSize: Theme.pxGameTitle
                            font.weight: Font.DemiBold
                            lineHeight: 0.95
                        }

                        StageText {
                            id: continueFacts
                            visible: stage._hasPanel
                            width: parent.width
                            // Light, as the focused row caption of the host page (03/12/2026, Marcello).
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.pixelSize: Theme.pxSmall
                            text: {
                                var parts = []
                                if (!stage._hasRunning) {
                                    parts.push(stage.lastPlayed.ago !== undefined && stage.lastPlayed.ago !== ""
                                               ? qsTr("Last played %1").arg(stage.lastPlayed.ago) : qsTr("Last played"))
                                    if (stage.lastPlayed.total !== undefined && stage.lastPlayed.total !== "")
                                        parts.push(qsTr("%1 total").arg(stage.lastPlayed.total))
                                }
                                // (No «on <host>»: the host's name is in the dock right below, S1.)
                                return parts.join(" · ")
                            }
                        }

                        Row {
                            spacing: actionRow.spacing

                            StageButton {
                                visible: stage._hasPanel
                                bare: true
                                index: stage.actions.length
                                label: stage._hasRunning ? qsTr("Resume") : qsTr("Play")
                                disabled: !stage._panelActionEnabled
                                onClicked: {
                                    stage.actionIndex = stage.actions.length
                                    stage.activated(stage._panelActionKind)
                                }
                            }

                            StageButton {
                                visible: stage._desktopShown
                                bare: true
                                index: stage._desktopIndex
                                label: qsTr("Desktop")
                                disabled: !stage._hostReady
                                onClicked: {
                                    stage.actionIndex = stage._desktopIndex
                                    stage.activated("desktop")
                                }
                            }
                        }
                    }
                }
            }

            // ═════════════════════════════════════════════════════════════════════════
            // The dock — the host, along the bottom
            // ═════════════════════════════════════════════════════════════════════════
            GlassPanel {
                id: dock
                visible: !stage.addMode
                anchors.left: parent.left
                anchors.leftMargin: stage._px(17)      // inside the tile, all round (mockup 24)
                anchors.rightMargin: stage._px(17)
                anchors.bottomMargin: stage._px(17)
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: dockLeft.implicitHeight + stage._px(44)
                radius: stage._px(15)
                onPicture: stage._onTile

                Column {
                    id: dockLeft
                    anchors.left: parent.left
                    anchors.leftMargin: Math.round(32 * Theme.k)
                    anchors.right: actionRow.left
                    anchors.rightMargin: stage._px(20)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Math.round(12 * Theme.k)

                    // Name · profile with its triggers · state.
                    Row {
                        spacing: Math.round(24 * Theme.k)

                        Text {
                            id: nameText
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: stage.hostName
                            color: stage._onBg
                            font.family: Theme.family
                            font.pixelSize: Theme.pxH1
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            width: Math.min(implicitWidth, dockLeft.width * 0.45)
                        }

                        Row {
                            id: profileCluster
                            anchors.verticalCenter: parent.verticalCenter
                            visible: stage._hasProfiles
                            // 14 (03/12/2026, Marcello): at 6 the chip's focus ring stood against LT and RT.
                            spacing: stage._px(14)

                            Item {
                                anchors.verticalCenter: parent.verticalCenter
                                width: stage._px(30); height: stage._px(22)
                                ActionHint {
                                    anchors.centerIn: parent
                                    buttonKey: "LT"
                                    keyLabel: "Q"
                                    size: stage._px(20)
                                    onDark: stage._onTile
                                    opacity: ltMouse.containsMouse ? 1.0 : 0.85
                                }
                                MouseArea {
                                    id: ltMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: stage.activated("prevProfile")
                                }
                            }

                            // The profile in use: a control like the others (G4: a value, not a
                            // selection), a stop of the focus — A opens the profile list (S1, 01/12/2026).
                            Item {
                                id: profileBadge
                                anchors.verticalCenter: parent.verticalCenter
                                width: profileBadgeText.implicitWidth + Math.round(32 * Theme.k)
                                height: Math.round(40 * Theme.k)
                                readonly property bool _hovered: profileBadgeMouse.containsMouse && stage.pointerMode
                                ReliefFill {
                                    anchors.fill: parent
                                    radius: Math.round(8 * Theme.k)
                                    u: stage._u
                                    onPicture: stage._onTile
                                    // The profile in use, in the accent like the host chosen in the strip
                                    // (03/12/2026, Marcello): «in use» is a state (G4 D6).
                                    selected: true
                                    hot: stage.zoneActive && stage._onChip && !stage.pointerMode
                                    hovered: profileBadge._hovered
                                }
                                Text {
                                    id: profileBadgeText
                                    anchors.centerIn: parent
                                    text: stage.activeProfileSlot >= 0 && stage.activeProfileName.length > 0
                                              ? stage.activeProfileName : qsTr("Global")
                                    color: stage._onBg
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.weight: Font.Medium
                                }
                                // 8.7.1 (#53): a click drops the profile list.
                                MouseArea {
                                    id: profileBadgeMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: stage.activated("profileList")
                                }
                            }

                            Item {
                                anchors.verticalCenter: parent.verticalCenter
                                width: stage._px(30); height: stage._px(22)
                                ActionHint {
                                    anchors.centerIn: parent
                                    buttonKey: "RT"
                                    keyLabel: "E"
                                    size: stage._px(20)
                                    onDark: stage._onTile
                                    opacity: rtMouse.containsMouse ? 1.0 : 0.85
                                }
                                MouseArea {
                                    id: rtMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: stage.activated("nextProfile")
                                }
                            }
                        }

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: stage._px(8); height: width; radius: width / 2
                            color: stage._stateColor
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: stage._subLine.length > 0 ? stage._stateLabel + " · " + stage._subLine : stage._stateLabel
                            color: stage._onBg2
                            font.family: Theme.family
                            font.pixelSize: Theme.pxBody
                            elide: Text.ElideRight
                            width: Math.min(implicitWidth, Math.max(stage._px(80),
                                       dockLeft.width - nameText.width - (profileCluster.visible ? profileCluster.width : 0) - stage._px(60)))
                        }
                    }

                    // The next launch's settings, then the link, Tailscale and StreamTweak's state. Shrunk
                    // to fit when it has to, never wrapped (the 6.0.0 rule of the card's lines).
                    Item {
                        width: parent.width
                        readonly property real _fit: Math.min(1, width / Math.max(1, chipsRow.implicitWidth))
                        height: chipsRow.implicitHeight * _fit
                        visible: chipsRow.implicitWidth > 0

                        Row {
                            id: chipsRow
                            scale: parent._fit
                            transformOrigin: Item.TopLeft
                            spacing: Math.round(8 * Theme.k)

                            // The next launch's settings on one line (Home C, 26/11/2026), as on the host
                            // page; the chips left are states.
                            // The next launch's settings, each in a small badge (Marcello, 01/12/2026: they
                            // read better as badges than as one line broken by dots).
                            // Grouped by subject, each with its icon (Marcello, 02/12/2026): the picture
                            // (resolution · frame rate · HDR) in one badge, then bitrate, codec, audio.
                            Repeater {
                                model: {
                                    if (!stage.online || !stage.paired) return []
                                    var video = [stage._resLabel(), stage._effFps + " FPS"]
                                    if (stage._effHdr) video.push("HDR")
                                    return [
                                        { glyph: "\uE714", text: video.join(" · ") },                          // Video
                                        { glyph: "\uEC4A", text: (stage._effBitrate / 1000).toFixed(0) + " Mbps" }, // SpeedHigh
                                        { glyph: "", text: stage._codecLabel(stage._effCodec) },         // MapLayers «Strati» (Marcello, 02/12)
                                        { glyph: "\uE767", text: stage._audioLabel(stage._effAudio) }          // Volume
                                    ]
                                }
                                DockChip { text: modelData.text; glyph: modelData.glyph }
                            }

                            // The host's link (its speed only), the GPU and Tailscale, badges like the
                            // settings (Marcello, 01/12/2026), a step apart from them. StreamTweak's state
                            // is on its button.
                            // A dot between this device's badges and the host's (Marcello, 04/12/2026), where
                            // there was an empty step of 8.
                            Text {
                                visible: linkChips.count > 0
                                anchors.verticalCenter: parent.verticalCenter
                                text: "·"
                                color: stage._onBg2
                                font.family: Theme.family
                                font.pixelSize: Theme.pxBody
                                font.bold: true
                            }
                            Repeater {
                                id: linkChips
                                model: {
                                    var m = []
                                    // None while the host is offline (Marcello, 08/12/2026): nothing of it is
                                    // live then, and Tailscale — a saved address — stood alone after the dot.
                                    if (!stage.online) return m
                                    // The host's network card, its icon saying how this device reaches
                                    // it (Marcello, 02/12/2026): a cable with the card's speed; Wi-Fi
                                    // in words, the wired card's speed is not the one in use; the
                                    // network icon over Tailscale or anything else; the cable when
                                    // an older host does not say.
                                    if (stage.hostLinkText.length > 0) {
                                        var v = stage.hostLinkVia
                                        m.push(v === "wifi" ? { text: qsTr("Wi-Fi"), icon: "", glyph: "\uE701" }
                                             : v === "tailscale" || v === "other" ? { text: stage.hostLinkText, icon: "", glyph: "\uE968" }
                                             : { text: stage.hostLinkText, icon: "", glyph: "\uE839" })
                                    }
                                    if (stage.gpuModel.length > 0)
                                        m.push({ text: stage.gpuModel, icon: "", glyph: "" })
                                    if (stage.hasTailscale)
                                        // The icon alone (Marcello, 01/12/2026: no «available»).
                                        m.push({ text: "", glyph: "",
                                                 icon: stage._onTile || !Theme.light ? "qrc:/res/tailscale.svg"
                                                                                     : "qrc:/res/tailscale_dark.svg" })
                                    return m
                                }
                                DockChip { text: modelData.text; icon: modelData.icon; glyph: modelData.glyph }
                            }

                            Repeater {
                                model: {
                                    var c = []
                                    if (stage.linkChanging)
                                        c.push({ text: qsTr("Link"), dot: stage._onBgWarning })
                                    else if (stage.justReady)
                                        c.push({ text: stage.justReadyText, dot: stage._onBgOnline, tick: true })
                                    return c
                                }
                                DockChip { text: modelData.text; dot: modelData.dot; tick: modelData.tick === true }
                            }
                        }
                    }

                    // The link: changing now (amber), or what the next launch will do to it.
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        visible: text.length > 0
                        font.family: Theme.family
                        font.pixelSize: Theme.pxSmall
                        font.weight: Font.Medium
                        color: stage.cantSwitchLink && !stage.linkChanging && !stage.willSwitchLink ? stage._onBg2 : stage._onBgWarning
                        text: stage.linkChanging && stage.linkChangeText.length > 0
                              ? stage.linkChangeLabel + " · " + stage.linkChangeText
                              : stage.willSwitchLink ? qsTr("On launch") + " → " + stage.linkSwitchText
                              : stage.cantSwitchLink ? qsTr("Link match") + " · " + qsTr("enable it in StreamTweak")
                              : ""
                    }
                }

                // The buttons, dimmed while the link renegotiates.
                Row {
                    id: actionRow
                    anchors.right: parent.right
                    anchors.rightMargin: Math.round(32 * Theme.k)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Math.round(16 * Theme.k)
                    opacity: stage.linkChanging ? 0.4 : 1.0
                    enabled: !stage.linkChanging
                    Behavior on opacity {
                        enabled: !Theme.reduceAnimations
                        NumberAnimation { duration: Theme.motionBase }
                    }

                    Repeater {
                        id: actionRep
                        model: stage.addMode ? [] : stage.actions
                        StageButton {
                            index: model.index
                            label: modelData.label
                            mark: modelData.mark === true
                            disabled: modelData.disabled
                            danger: modelData.danger
                            since: modelData.since !== undefined ? modelData.since : ""
                            streamTweakState: !mark ? 0 : (stage.authState === "authorized" && stage.streamTweakReason.length === 0 ? 1 : 2)
                            onClicked: {
                                stage.actionIndex = index
                                stage.activated(modelData.kind)
                            }

                            // StreamTweak's state as a dot on its button (it was a chip on 8.8.4's card).
                            Rectangle {
                                visible: parent.mark && (stage.authState === "pending" || stage.authState === "denied")
                                anchors.top: parent.top
                                anchors.right: parent.right
                                anchors.margins: stage._px(5)
                                width: stage._px(7); height: width; radius: width / 2
                                color: stage._authColor
                            }
                        }
                    }
                }

                // Why the focused button is greyed (StreamTweak's), under the row.
                Text {
                    anchors.right: actionRow.right
                    anchors.top: actionRow.bottom
                    anchors.topMargin: stage._px(4)
                    visible: text.length > 0
                    text: {
                        if (!stage.zoneActive || stage.pointerMode) return ""
                        var i = stage.actionIndex
                        if (i < 0 || i >= stage.actions.length) return ""
                        var a = stage.actions[i]
                        return (a.disabled && a.reason !== undefined) ? a.reason : ""
                    }
                    color: stage._onBg2
                    font.family: Theme.family
                    font.pixelSize: Theme.pxCaption
                }
            }
        }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Add a host — a slab of glass in the middle
    // ═════════════════════════════════════════════════════════════════════════
    GlassPanel {
        id: addSlab
        visible: stage.addMode
        anchors.centerIn: parent
        width: Math.min(parent.width, addColumn.implicitWidth + stage._px(72))
        height: addColumn.implicitHeight + stage._px(64)
        radius: stage._px(18)

        Column {
            id: addColumn
            anchors.centerIn: parent
            spacing: stage._px(16)

            Text {
                text: qsTr("Add a host")
                color: Theme.text
                font.family: Theme.family
                font.pixelSize: Theme.pxDisplay
                font.weight: Font.Bold
            }
            Text {
                text: stage._subLine
                color: Theme.text2
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
            }
            Row {
                visible: stage.discovering
                spacing: stage._px(12)
                Spinner {
                    anchors.verticalCenter: parent.verticalCenter
                    bodySize: stage._px(14)
                    running: visible
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Hosts found on the network appear in the bar above.")
                    color: Theme.text2
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                }
            }
            Row {
                spacing: stage._px(8)
                Repeater {
                    model: stage.addMode ? stage.actions : []
                    StageButton {
                        index: model.index
                        label: modelData.label
                        onPicture: false
                        onClicked: {
                            stage.actionIndex = index
                            stage.activated(modelData.kind)
                        }
                    }
                }
            }
        }
    }
}
