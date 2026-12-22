import QtQuick

import Theme 1.0

// «Wait for the game to appear». Facts: Session::waitsForGame (never on a resume), StreamSegue's three
// steps Connect, Launch, Load, B reveals the host at once (gamepad.cpp, m_StreamWindowHidden), off by
// default (waitForGameOnScreen).
GuideScene {
    id: sc

    stills: [2600, 6600, 11900]
    readonly property bool curtain: step === 1 ? t < 7900 : step === 2 && t < 10900
    readonly property real load: step === 1 ? linear(6000, 7800) : linear(9000, 14000)
    readonly property bool game: step === 0 ? t > 3700 : step === 1 && t >= 7900
    function pressed(s, i) { return s === 2 && taps([10900]) }

    GuideKit.Desktop {}
    // the game's own start-up, on the host's desktop
    Rectangle {
        anchors.centerIn: parent; width: 760; height: 430; radius: 14; color: "#20262c"; border.color: "#50ffffff"; border.width: 2
        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 90; text: "Glider"; font.pixelSize: 64; font.weight: Font.DemiBold }
        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 200; text: "Preparing…"; color: Theme.stageText2; font.pixelSize: 34 }
        Rectangle { x: 100; y: 300; width: 560; height: 14; radius: 7; color: "#30ffffff" }
        Rectangle { x: 100; y: 300; width: 560 * ((sc.t % 1800) / 1800); height: 14; radius: 7; color: "#c0ffffff" }
    }
    GuideGame { anchors.fill: parent; visible: sc.game; k: sc.t / sc.loop }
    // the launch screen
    Item {
        anchors.fill: parent; visible: sc.curtain
        GuideCover { anchors.fill: parent; wide: true; kind: 0 }
        Rectangle { anchors.fill: parent; color: "#9a060a0d" }
        GuideKit.Frame {
            GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 320; text: "Glider"; font.pixelSize: 130; font.weight: Font.DemiBold }
            GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 510; text: "Starting Glider…"; color: Theme.stageText2; font.pixelSize: 40 }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter; y: 640; spacing: 24
                Repeater {
                    model: ["Connect", "Launch", "Load"]
                    Item {
                        readonly property real p: index === 2 ? sc.load : sc.step === 1 ? sc.linear(4500 + index * 750, 5250 + index * 750) : 1
                        width: 330; height: 70
                        Rectangle { width: parent.width; height: 12; radius: 6; color: "#30ffffff" }
                        Rectangle { width: parent.width * parent.p; height: 12; radius: 6; color: Theme.darkAccent }
                        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 26; text: modelData; font.pixelSize: 32; color: parent.p > 0 ? Theme.stageText : Theme.stageText2 }
                    }
                }
            }
            Row { anchors.horizontalCenter: parent.horizontalCenter; y: 860; spacing: 20
                GuideKit.Glyph { key: "B"; size: 54; down: sc.step === 2 && sc.pressed(2, 0); anchors.verticalCenter: parent.verticalCenter }
                GuideKit.Txt { text: "See the host"; font.pixelSize: 38; anchors.verticalCenter: parent.verticalCenter } }
        }
    }
}
