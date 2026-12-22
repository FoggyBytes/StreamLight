import QtQuick

import Theme 1.0

// A host off, woken and signed in from here. Facts: WakeDialog's three steps, HomeScreen._openUnlockPad
// (the pad opens by itself when the host answers that it is locked), UnlockPad (3 attempts, «Sign in»),
// _closeUnlockSession (nothing is left running).
GuideScene {
    id: sc

    loop: 14500
    cuts: [4800, 10200]
    starts: [0, 4800, 10200]
    stills: [3600, 8600, 12400]
    readonly property var presses: [5700, 6400, 7100, 7800, 9200]
    readonly property int digits: Math.min(4, count(presses))
    // The key under the cursor at each press: 2 5 8 0, then Sign in.
    readonly property int key: [1, 4, 7, 10, 11, 11][count([5850, 6550, 7250, 7950])]
    function pressed(s, i) { return s === 0 ? taps([700]) : s === 1 ? taps(presses) : false }

    GuideKit.Floor {}
    GuideKit.Frame {
        GuideKit.Screen {
            x: 100; y: 300; width: 720; label: "Host"
            lit: sc.t > 2100
            Rectangle {
                anchors.fill: parent; visible: sc.t < 9900; color: "#1c4460"
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 90; width: 110; height: 110; radius: 55; color: "#8fb4c8" }
                GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 220; text: "Marta"; font.pixelSize: 36 }
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 284; width: 280; height: 54; radius: 6; color: "#a0ffffff"
                    GuideKit.Txt { anchors.centerIn: parent; text: sc.step === 1 && sc.digits > 0 ? "••••".substring(0, sc.digits) : "PIN"; color: "#22323c" } }
            }
            GuideKit.Desktop { visible: sc.t >= 9900 }
        }
        // the wake
        GuideKit.Panel {
            visible: sc.step === 0 && sc.t > 800
            x: 980; y: 260; width: 840; height: 480; radius: 30
            GuideKit.Txt { x: 50; y: 44; text: "Waking FOGGY"; font.pixelSize: 48; font.weight: Font.DemiBold }
            Repeater {
                model: [["Wake signal sent", 1000, ""], ["Host on the network", 2500, "24.3 s"], ["StreamTweak ready", 4100, "15.8 s"]]
                Item {
                    readonly property bool done: sc.t > modelData[1]
                    x: 50; y: 150 + index * 98; width: 740; height: 80
                    GuideKit.Dot { width: 24; height: 24; radius: 12; anchors.verticalCenter: parent.verticalCenter; color: parent.done ? Theme.stageOnline : Theme.stageOffline }
                    GuideKit.Txt { x: 50; anchors.verticalCenter: parent.verticalCenter; text: modelData[0]; font.pixelSize: 38; opacity: parent.done ? 1 : 0.6 }
                    GuideKit.Txt { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: parent.done ? modelData[2] : ""; color: Theme.stageText2; font.pixelSize: 32 }
                }
            }
        }
        // the PIN pad
        Item {
            visible: sc.step === 1
            x: 980; y: 90; width: 840; height: 900
            GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; text: "Unlock FOGGY"; font.pixelSize: 48; font.weight: Font.DemiBold }
            Row { anchors.horizontalCenter: parent.horizontalCenter; y: 92; spacing: 26
                Repeater { model: 4; Rectangle { width: 28; height: 28; radius: 14; color: index < sc.digits ? Theme.darkAccent : "transparent"; border.color: Theme.darkAccent; border.width: 4 } } }
            Grid {
                anchors.horizontalCenter: parent.horizontalCenter; y: 170; columns: 3; spacing: 20
                Repeater {
                    model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "⌫", "0", "✓"]
                    Rectangle {
                        readonly property bool cur: index === sc.key
                        width: 200; height: 140; radius: 20
                        color: cur ? Qt.rgba(Theme.darkAccent.r, Theme.darkAccent.g, Theme.darkAccent.b, 0.25) : "#1a242a"
                        border.color: cur ? Theme.darkAccent : "#30ffffff"; border.width: cur ? 5 : 2
                        GuideKit.Txt { anchors.centerIn: parent; text: modelData; font.pixelSize: 54 }
                    }
                }
            }
        }
        // Home again
        GuideKit.Panel {
            visible: sc.step === 2
            x: 980; y: 330; width: 840; height: 340; radius: 30
            Row { x: 50; y: 60; spacing: 24
                GuideKit.Dot { width: 26; height: 26; radius: 13; anchors.verticalCenter: parent.verticalCenter }
                GuideKit.Txt { text: "FOGGY"; font.pixelSize: 60; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                GuideKit.Txt { text: "Online"; font.pixelSize: 36; color: Theme.stageText2; anchors.verticalCenter: parent.verticalCenter } }
            Row { x: 50; y: 200; spacing: 24
                GuideKit.Btn { label: "Open"; hot: true; height: 80; px: 34 }
                GuideKit.Btn { label: "Profiles"; height: 80; px: 34 }
                GuideKit.Btn { label: "Options"; height: 80; px: 34 } }
        }
    }
}
