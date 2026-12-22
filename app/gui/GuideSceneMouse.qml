import QtQuick

import Theme 1.0

// Mouse control with the controller: Start held for 0.75 s and let go, the right stick the pointer,
// RB and RT the two clicks, View a keyboard on the host. Facts: gamepad.cpp (the toggle is on the
// RELEASE, past MOUSE_EMULATION_LONG_PRESS_TIME), Session's notice of 4 s, toggleHostKeyboard.
GuideScene {
    id: sc

    stills: [3200, 7000, 11200]
    readonly property real a: ramp(4900, 6300)
    readonly property real b: ramp(7100, 7800)
    readonly property bool opened: t >= 6700
    readonly property bool menu: t >= 8100 && t < 9500
    readonly property real keyb: ramp(9900, 10200)
    stickX: on(4900, 6000) ? 0.9 : on(7100, 7700) ? -0.7 : 0
    stickY: on(4900, 6000) ? -0.4 : on(7100, 7700) ? 0.6 : 0
    function pressed(s, i) {
        if (s === 0) return on(900, 2100)
        if (s === 1) return i === 0 ? Math.abs(stickX) > 0.3 : i === 1 ? taps([6600]) : taps([8000])
        return taps([9900])
    }

    GuideKit.Desktop {}
    Repeater {
        model: ["#5ab6f0", "#e8b04a", "#6fcf97"]
        Rectangle { x: 90; y: 80 + index * 170; width: 92; height: 92; radius: 18; color: modelData; opacity: 0.9 }
    }
    GuideKit.Frame {
        Rectangle {
            visible: sc.opened
            x: 620; y: 150; width: 940; height: 560; radius: 18; color: "#f3f5f8"
            Rectangle { width: parent.width; height: 70; radius: 18; color: "#e1e7ec" }
            GuideKit.Txt { x: 30; y: 16; text: "Notes"; color: "#1b1f24"; font.pixelSize: 32 }
            GuideKit.Txt { x: 40; y: 110; text: "hello".substring(0, sc.count([10700, 11000, 11300, 11600, 11900])) + (sc.step === 2 ? "|" : ""); color: "#1b1f24"; font.pixelSize: 40 }
        }
        Rectangle {
            x: 1300; y: 330; width: 170; height: 170; radius: 24; color: "#fff1c9"; visible: !sc.opened
            GuideKit.Txt { anchors.centerIn: parent; text: "Notes"; color: "#5a4a18"; font.pixelSize: 32 }
        }
        Rectangle {
            visible: sc.menu
            x: 960; y: 520; width: 300; height: 210; radius: 14; color: "#f9fafb"; border.color: "#30000000"; border.width: 2
            Column { x: 30; y: 20; spacing: 18
                Repeater { model: ["Cut", "Copy", "Paste"]; GuideKit.Txt { text: modelData; color: "#1b1f24"; font.pixelSize: 32 } } }
        }
        // the touch keyboard of Windows, on the host
        Rectangle {
            visible: sc.keyb > 0
            x: 260; y: 1080 - 380 * sc.keyb; width: 1400; height: 340; radius: 18; color: "#e8ecef"
            Column {
                anchors.horizontalCenter: parent.horizontalCenter; y: 26; spacing: 12
                Repeater {
                    model: [10, 9, 7]
                    Row { anchors.horizontalCenter: parent.horizontalCenter; spacing: 12
                        Repeater { model: modelData; Rectangle { width: 118; height: 86; radius: 10; color: "white" } } }
                }
            }
        }
        GuideKit.Pointer {
            visible: sc.t > 2100
            x: sc.b > 0 ? sc.mix(1380, 960, sc.b) : sc.mix(700, 1380, sc.a)
            y: sc.b > 0 ? sc.mix(420, 520, sc.b) : sc.mix(760, 420, sc.a)
        }
    }
    // the notice, for four seconds
    Rectangle {
        visible: sc.on(2100, 6100)
        opacity: 1 - sc.linear(5700, 6100)
        x: 50; y: parent.height - height - 120
        width: 600; height: 190; radius: 24; color: "#eb0f1519"; border.color: "#40ffffff"; border.width: 2
        GuideKit.Txt { x: 34; y: 22; text: "Mouse control on"; font.pixelSize: 36 }
        Row { x: 34; y: 76; spacing: 14
            GuideKit.Glyph { key: "SELECT"; size: 38; anchors.verticalCenter: parent.verticalCenter }
            GuideKit.Txt { text: "opens the keyboard"; color: Theme.stageText2; font.pixelSize: 28; anchors.verticalCenter: parent.verticalCenter } }
        Row { x: 34; y: 128; spacing: 14
            GuideKit.Txt { text: "Hold"; color: Theme.stageText2; font.pixelSize: 28; anchors.verticalCenter: parent.verticalCenter }
            GuideKit.Glyph { key: "START"; size: 38; anchors.verticalCenter: parent.verticalCenter }
            GuideKit.Txt { text: "to turn it off"; color: Theme.stageText2; font.pixelSize: 28; anchors.verticalCenter: parent.verticalCenter } }
    }
}
