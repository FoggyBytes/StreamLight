import QtQuick

import Theme 1.0
import GameArt 1.0

/*
 * ── Curtain preview (9.0.0, plan phase 7 — development only) ─────────────────────────────────
 *
 * Opened on top of the shell when the app starts with STREAMLIGHT_CURTAIN_PREVIEW set (main.cpp),
 * never otherwise: the launch curtain, the quit curtain or the PIN pad on their own, with no
 * stream and no host — so they can be looked at, and grabbed (STREAMLIGHT_GRAB), without
 * launching a game. The value is `<what>[;<game>[;<picture>]]`:
 *
 *   launch   the launch curtain, its steps going round every 3 s (Connect · Launch · Load)
 *   slow     the same, with the amber «Taking longer than usual»
 *   quit     the quit curtain
 *   pin      the PIN pad; <picture> = a local picture to stand for the host's, else Nebbia
 *   error    the stream error over the launch curtain (S49), as StreamSegue fills it
 *
 * <game> is a name as the host lists it: its wallpaper and logo come from GameArt's cache.
 * Esc / B leaves (main.qml's StackView pops it).
 */
Item {
    id: cp

    readonly property var _args: (typeof curtainPreview === "string" ? curtainPreview : "launch").split(";")
    readonly property string mode: _args[0]
    readonly property string game: _args.length > 1 && _args[1] !== "" ? _args[1] : "Elden Ring"
    readonly property string picture: _args.length > 2 ? _args[2] : ""
    // A fourth value holds the launch on one step (0-3), for a capture: the steps stop going round.
    readonly property int fixedStage: _args.length > 3 && _args[3] !== "" ? parseInt(_args[3]) : -1
    readonly property bool quit: mode === "quit"
    readonly property bool pin: mode === "pin"
    readonly property bool error: mode === "error"
    Timer {
        interval: 1500; running: cp.error
        onTriggered: {
            streamSegueErrorDialog.headerText = qsTr("Could not start %1").arg(cp.game)
            streamSegueErrorDialog.resultText = "RTSP handshake failed"
            streamSegueErrorDialog.text = qsTr("Check the firewall and port forwarding for ports %1").arg("48010") + "
" + qsTr("Error %1").arg(10060)
            streamSegueErrorDialog.open()
        }
    }

    focus: true
    Keys.onEscapePressed: stackView.pop()

    property int stage: fixedStage >= 0 ? fixedStage : 0
    Timer {
        interval: 3000; repeat: true
        running: !cp.quit && !cp.pin && !cp.error && cp.fixedStage < 0
        onTriggered: cp.stage = (cp.stage + 1) % 4
    }

    CurtainBackdrop {
        anchors.fill: parent
        visible: !cp.pin
        running: visible && !cp.quit
        hero: GameArt.revision >= 0 ? GameArt.hero(cp.game) : ""
        darkness: cp.quit ? 0.55 : 0.18 + 0.14 * Math.min(3, cp.stage)
    }
    CurtainHorizon {
        anchors.fill: parent
        visible: !cp.pin
        hostName: "FOGGY"
        // As Session.streamBadges and the launcher's link badge (10/12/2026).
        badges: [{ glyph: "", text: "4K · 116 FPS · HDR" }, { glyph: "", text: "1180 Mbps" },
                 { glyph: "", text: "PyroWave" }, { glyph: "", text: "7.1" }]
        hostBadge: ({ glyph: "", text: "2.5 Gbps" })
        logo: GameArt.revision >= 0 ? GameArt.logo(cp.game) : ""
        gameName: cp.game
        tone: cp.quit ? "quit" : cp.stage >= 3 ? "done" : "busy"
        status: cp.quit ? qsTr("Closing the game on %1").arg("FOGGY")
              : [qsTr("Connecting to %1").arg("FOGGY"), qsTr("Starting %1").arg(cp.game),
                 qsTr("Waiting for the game window"), qsTr("Ready")][cp.stage]
        amber: cp.mode === "slow" ? qsTr("Taking longer than usual") : ""
        segments: cp.quit ? [] : [qsTr("Connect"), qsTr("Launch"), qsTr("Load")]
        stage: cp.stage
    }

    // The way out, as StreamSegue draws it (its hintRow): B to see the host while the launch waits
    // for the game, X to cancel a few seconds in. Both shown here, so a capture has them.
    Row {
        visible: !cp.pin && !cp.quit && cp.stage < 3
        anchors.bottom: parent.bottom
        anchors.bottomMargin: cp.height * 0.035
        anchors.right: parent.right
        anchors.rightMargin: cp.height * 0.08
        spacing: cp.height * 0.024
        readonly property int _glyph: Math.max(22, Math.round(cp.height * 0.028))
        readonly property int _font: Math.max(10, Math.round(cp.height * 0.016))
        Repeater {
            model: [ { b: "B", k: "Esc", t: qsTr("See the host") }, { b: "X", k: "X", t: qsTr("Cancel") } ]
            Row {
                required property var modelData
                spacing: cp.height * 0.008
                ActionHint {
                    anchors.verticalCenter: parent.verticalCenter
                    buttonKey: modelData.b
                    keyLabel: modelData.k
                    size: parent.parent._glyph
                    onDark: true
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.t
                    font.family: Theme.family
                    font.pointSize: parent.parent._font
                    color: Theme.stageText2
                }
            }
        }
    }

    PinBackdrop {
        id: pinBackdrop
        anchors.fill: parent
        visible: cp.pin
        picture: cp.picture
    }

    // Shown a moment later, as StreamSegue shows it: the pad takes its focus when it appears.
    Timer { interval: 300; running: cp.pin; onTriggered: pad.visible = true }
    UnlockPad {
        id: pad
        anchors.fill: parent
        visible: false
        hostName: "FOGGY"
        pinLength: 2
        onPicture: pinBackdrop.showingPicture
        onCancelPressed: stackView.pop()
    }
}
