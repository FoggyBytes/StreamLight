import QtQuick

import StreamingPreferences 1.0
import Theme 1.0

// The Guide's Quick menu: a stream of an invented game, the wheel opened, a command chosen with the
// right stick, and what it did on the host. Mockup: docs/mockups/guida (22/12/2026).
GuideScene {
    id: sc

    loop: 13500
    cuts: [4000, 8600]
    starts: [1300, 4000, 8600]
    stills: [2700, 7000, 11000]

    // Step 1: the shortcut's buttons go down one after the other, then up together. Step 3: A.
    function pressed(s, i) {
        if (s === 0) return chord(0, i, 1500)
        if (s === 1) return _lean > 0.3
        return t > 8950 && t < 9400
    }
    // From Task view, at the top, clockwise to Task Manager; then the stick is let go.
    readonly property real _lean: ramp(4500, 4700) * (1 - ramp(7500, 7700))
    readonly property real _angle: 45 * (ramp(4700, 5000) + ramp(5600, 5900) + ramp(6500, 6800))
    stickX: _lean * Math.sin(_angle * Math.PI / 180)
    stickY: -_lean * Math.cos(_angle * Math.PI / 180)
    // Up as soon as the last button is down, gone as soon as A is: the stream does not fade it.
    readonly property real _wheel: t >= chordDown(0, 1500) && t < 9000 ? 1 : 0
    readonly property real _window: ramp(9500, 9720)

    GuideGame { anchors.fill: parent; k: sc.t / sc.loop }

    // ── Windows' Task Manager, on the host: what the command did ──
    Rectangle {
        id: tm
        visible: sc._window > 0
        opacity: sc._window
        scale: 0.94 + 0.06 * sc._window
        width: 1080; height: 690
        x: (parent.width - width) / 2; y: (parent.height - height) / 2
        radius: 16
        color: "#f3f5f8"
        border.color: "#40000000"; border.width: 1
        component TmText: Text { color: "#1b1f24"; font.family: Theme.family; font.pixelSize: 27 }
        TmText { x: 32; y: 22; text: "Task Manager"; font.pixelSize: 30; font.weight: Font.DemiBold }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 30
            y: 32; spacing: 34
            Rectangle { width: 20; height: 2; y: 9; color: "#4a5158" }
            Rectangle { width: 18; height: 18; color: "transparent"; border.color: "#4a5158"; border.width: 2 }
            Item {
                width: 18; height: 18
                Rectangle { anchors.centerIn: parent; width: 24; height: 2; rotation: 45; color: "#4a5158"; antialiasing: true }
                Rectangle { anchors.centerIn: parent; width: 24; height: 2; rotation: -45; color: "#4a5158"; antialiasing: true }
            }
        }
        Rectangle { y: 84; width: parent.width; height: 2; color: "#18000000" }
        Repeater {
            model: [["Name", "CPU", "Memory"], ["Glider", "41 %", "6.2 GB"], ["Streaming server", "3 %", "310 MB"],
                    ["Desktop Window Manager", "2 %", "190 MB"], ["Windows Explorer", "1 %", "142 MB"],
                    ["Antivirus", "0 %", "96 MB"], ["System", "0 %", "24 MB"]]
            Item {
                id: tr
                x: 24; y: 98 + index * 82
                width: tm.width - 48; height: 74
                readonly property color _tone: index === 0 ? "#5b646d" : "#1b1f24"
                Rectangle { anchors.fill: parent; radius: 10; color: index === 1 ? "#d6e8f8" : "transparent" }
                TmText { x: 20; anchors.verticalCenter: parent.verticalCenter; text: modelData[0]; color: tr._tone; font.weight: index === 1 ? Font.DemiBold : Font.Normal }
                TmText { x: 660; width: 130; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter; text: modelData[1]; color: tr._tone }
                TmText { x: 850; width: 160; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter; text: modelData[2]; color: tr._tone }
            }
        }
    }

    // ── The wheel, on the side the stream opens it (away from the Card), larger so it reads here ──
    QuickMenuWheel {
        readonly property bool _left: StreamingPreferences.overlayPosition === StreamingPreferences.OVP_TOP_RIGHT
        visible: sc._wheel > 0
        prompts: true
        selected: Math.round(sc._angle / 45)
        scale: 1.4
        transformOrigin: _left ? Item.Left : Item.Right
        x: _left ? 40 : parent.width - width - 40
        y: (parent.height - height) / 2
    }
}
