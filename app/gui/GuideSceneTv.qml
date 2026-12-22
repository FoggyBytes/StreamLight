import QtQuick

import Theme 1.0

// The LG TV that follows this PC. Facts: TvPairDialog (the TV asks, Allow with its remote), the rows of
// Settings → TV: on at start, sign-in screen included, off at shut down, a restart or sleep leaves it
// on, a TV showing something else is left alone (offOnlyIfShowingPc, on by default).
GuideScene {
    id: sc

    stills: [2800, 7400, 11800]
    readonly property bool pcOn: step === 0 || (step === 1 ? t > 5200 : t < 10400)
    readonly property bool tvOn: step === 0 || (step === 1 ? t > 6300 : t < 11000)
    readonly property bool allowed: t > 3300

    GuideKit.Floor {}
    GuideKit.Frame {
        // the TV
        Rectangle {
            x: 560; y: 110; width: 1240; height: 716; radius: 14; color: "#05080a"; border.color: "#46545c"; border.width: 5
            Item {
                x: 12; y: 12; width: parent.width - 24; height: parent.height - 24; clip: true
                visible: sc.tvOn
                Rectangle { anchors.fill: parent; color: "#1c4460"
                    visible: sc.step > 0
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 170; width: 150; height: 150; radius: 75; color: "#8fb4c8" }
                    GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 350; text: "Marta"; font.pixelSize: 50 }
                    GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 430; text: sc.step === 2 ? "Shutting down…" : "Sign in to Windows"; font.pixelSize: 34; color: "#d0e2ec" }
                }
                Rectangle { anchors.fill: parent; visible: sc.step === 0; color: "#2a2140"
                    GuideKit.Panel {
                        visible: !sc.allowed && sc.t > 900
                        anchors.centerIn: parent; width: 760; height: 320; color: "#f0181c26"
                        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 50; text: "StreamLight wants to connect"; font.pixelSize: 42 }
                        Row { anchors.horizontalCenter: parent.horizontalCenter; y: 180; spacing: 30
                            GuideKit.Btn { label: "Deny"; height: 80; px: 36 }
                            GuideKit.Btn { label: "Allow"; height: 80; px: 36; hot: sc.t > 2200 } }
                    }
                }
            }
            GuideKit.Dot { anchors.horizontalCenter: parent.horizontalCenter; y: parent.height + 16; width: 12; height: 12; color: sc.tvOn ? "transparent" : Theme.stageDanger }
        }
        GuideKit.Txt { x: 560; width: 1240; horizontalAlignment: Text.AlignHCenter; y: 880; text: "LG TV"; color: Theme.stageText2; font.pixelSize: 34 }
        // the PC
        Rectangle {
            x: 150; y: 420; width: 240; height: 406; radius: 18; color: "#1a242a"; border.color: "#46545c"; border.width: 4
            Rectangle { x: 40; y: 40; width: 160; height: 14; radius: 7; color: "#33434c" }
            Rectangle { x: 40; y: 72; width: 160; height: 14; radius: 7; color: "#33434c" }
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 300; width: 46; height: 46; radius: 23; color: sc.pcOn ? Theme.darkAccent : "#33434c" }
        }
        GuideKit.Txt { x: 70; width: 400; horizontalAlignment: Text.AlignHCenter; y: 880; text: sc.step === 1 && sc.t < 6300 && sc.pcOn ? "This PC starts" : "This PC"; color: Theme.stageText2; font.pixelSize: 34 }
        Rectangle { x: 390; y: 640; width: 170; height: 8; radius: 4; color: sc.pcOn && sc.tvOn ? Theme.darkAccent : "#33434c" }
        // paired
        GuideKit.Panel {
            visible: sc.step === 0 && sc.allowed
            x: 860; y: 380; width: 640; height: 170; opacity: sc.ramp(3300, 3600)
            Row { anchors.centerIn: parent; spacing: 22
                GuideKit.Dot { width: 24; height: 24; radius: 12; anchors.verticalCenter: parent.verticalCenter }
                GuideKit.Txt { text: "Paired with this PC"; font.pixelSize: 42 } }
        }
    }
}
