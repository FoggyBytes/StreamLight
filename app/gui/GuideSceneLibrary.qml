import QtQuick

import Theme 1.0
import InputHints 1.0

// The host's page: Shelf and Grid on the left stick's click, the ring Search · GAMES · APPS on the
// shoulders, the search that needs only a part of the name. Facts: AppsScreen (toggleLibraryLayout,
// the ring, enterSearch), backend/librarysearch.h.
GuideScene {
    id: sc

    stills: [2500, 6000, 12500]
    readonly property real grid: ramp(1600, 1900) * (1 - ramp(3500, 3800))
    readonly property int section: t < 5300 ? 1 : t < 6700 ? 2 : t < 7900 ? 1 : 0      // search, GAMES, APPS
    readonly property bool typing: t >= 9900
    readonly property string typed: "rail".substring(0, count([10600, 10950, 11300, 11650]))
    readonly property bool found: typed.length >= 2
    function pressed(s, i) {
        if (s === 0) return taps([1600, 3500])
        if (s === 1) return i === 1 ? taps([5300]) : taps([6700, 7900])
        return taps([9900])
    }

    GuideCover { anchors.fill: parent; wide: true; kind: 2 }
    Rectangle { anchors.fill: parent; color: "#a0060a0d" }
    GuideKit.Frame {
        GuideKit.Txt { x: 80; y: 62; text: "FOGGY"; font.pixelSize: 44; font.weight: Font.DemiBold }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; y: 50; spacing: 24
            GuideKit.Glyph { key: "LB"; down: sc.step === 1 && sc.pressed(1, 0); anchors.verticalCenter: parent.verticalCenter }
            GuideKit.Btn { label: sc.section === 0 ? (sc.typed.length > 0 ? sc.typed + "|" : "Search") : "Search"; sel: sc.section === 0; width: sc.section === 0 ? 300 : 170 }
            GuideKit.Btn { label: "GAMES"; sel: sc.section === 1 }
            GuideKit.Btn { label: "APPS"; sel: sc.section === 2 }
            GuideKit.Glyph { key: "RB"; down: sc.step === 1 && sc.pressed(1, 1); anchors.verticalCenter: parent.verticalCenter }
        }
        GuideKit.Txt {
            x: 80; y: 230; opacity: 1 - sc.grid
            text: sc.found ? "Moonrail" : sc.section === 2 ? "Desktop" : "Iron Vale"
            font.pixelSize: 84; font.weight: Font.DemiBold
        }
        GuideKit.Txt { x: 80; y: 395; opacity: (1 - sc.grid) * 0.8; text: sc.section === 0 ? "RESULTS" : "GAMES"; font.pixelSize: 26; font.weight: Font.DemiBold }
        Repeater {
            model: [2, 0, 1, 3, 4, 5, 6]
            GuideCover {
                readonly property bool cur: sc.found ? modelData === 3 : sc.section !== 2 && index === 0
                kind: modelData
                visible: !sc.found || modelData === 3
                width: sc.mix(200, 250, sc.grid); height: sc.mix(290, 362, sc.grid)
                x: sc.mix(80 + (sc.found ? 0 : index) * 232, 170 + (index % 5) * 332, sc.grid)
                y: sc.mix(440, 190 + Math.floor(index / 5) * 420, sc.grid)
                Rectangle { visible: parent.cur; anchors.fill: parent; anchors.margins: -9; radius: 22; color: "transparent"; border.color: Theme.darkAccent; border.width: 5 }
            }
        }
        GuideKit.Txt { x: 80; y: 770; visible: sc.section !== 0; opacity: (1 - sc.grid) * 0.8; text: "APPS"; font.pixelSize: 26; font.weight: Font.DemiBold }
        Repeater {
            model: [7, 8]
            GuideCover {
                visible: sc.section !== 0
                kind: modelData; width: 140; height: 200; opacity: 1 - sc.grid
                x: 80 + index * 172; y: 815
                Rectangle { visible: sc.section === 2 && index === 0; anchors.fill: parent; anchors.margins: -9; radius: 22; color: "transparent"; border.color: Theme.darkAccent; border.width: 5 }
            }
        }
        // the on-screen keyboard: only the pad opens it (VirtualKeyboard.offer)
        GuideKit.Panel {
            visible: sc.typing && InputHints.padActive
            x: 410; y: 1080 - 330 * sc.ramp(9900, 10200); width: 1100; height: 360; color: "#f5141d22"; radius: 24
            Column {
                anchors.horizontalCenter: parent.horizontalCenter; y: 24; spacing: 12
                Repeater {
                    model: ["qwertyuiop", "asdfghjkl", "zxcvbnm"]
                    Row {
                        id: kr
                        readonly property string line: modelData
                        anchors.horizontalCenter: parent.horizontalCenter; spacing: 12
                        Repeater {
                            model: kr.line.length
                            Rectangle {
                                readonly property string ch: kr.line.charAt(index)
                                readonly property bool down: sc.typed.length > 0 && sc.typed.charAt(sc.typed.length - 1) === ch && sc.t < 12000
                                width: 88; height: 80; radius: 10
                                color: down ? Qt.rgba(Theme.darkAccent.r, Theme.darkAccent.g, Theme.darkAccent.b, 0.4) : "#1fffffff"
                                GuideKit.Txt { anchors.centerIn: parent; text: parent.ch; font.pixelSize: 34 }
                            }
                        }
                    }
                }
            }
        }
    }
}
