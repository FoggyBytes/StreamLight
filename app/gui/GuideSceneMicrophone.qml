import QtQuick

import Theme 1.0

// The shared microphone (9.5.0, issue #68). Facts: MicShare and MicSender (off until turned on, one host at
// a time, a mute closes the microphone), Session::noteMicrophone (the notice, 4 s) and OverlayMicMuted (the
// icon, for as long as it is muted); on the host StreamTweak plays it into a virtual microphone.
GuideScene {
    id: sc

    stills: [3100, 7700, 12100]
    readonly property bool shared: t > 1900
    readonly property real go: ramp(5300, 6200)
    readonly property bool muted: t >= chordDown(2, 9900)
    readonly property bool talking: step === 1 ? t > 5000 : step === 2
    readonly property bool heard: t > 6200 && !muted
    function pressed(s, i) { return s === 2 && chord(2, i, 9900) }

    // A voice: five bars, still when there is none.
    component Voice: Row {
        property bool live: true
        property real h: 90
        property color tone: Theme.darkAccent
        height: h; spacing: h * 0.14
        Repeater {
            model: [0.55, 0.9, 1, 0.75, 0.5]
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.h * 0.14; radius: width / 2; color: parent.tone
                height: parent.h * (parent.live ? 0.2 + 0.8 * modelData * Math.abs(Math.sin(sc.t / 170 + index * 1.3)) : 0.14)
            }
        }
    }
    // The game with a voice chat open over it: the host's screen, and so the stream's.
    component Chat: Item {
        GuideGame { anchors.fill: parent; k: sc.t / sc.loop }
        Rectangle {
            anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 70
            width: 760; height: 380; radius: 34; color: "#f01a2126"
            GuideKit.Txt { x: 50; y: 40; text: "Voice chat"; font.pixelSize: 60; color: Theme.stageText2 }
            Rectangle {
                x: 50; y: 164; width: 150; height: 150; radius: 75; color: "#2f6f8c"
                border.color: sc.heard ? Theme.stageOnline : "transparent"; border.width: 12
                GuideKit.Txt { anchors.centerIn: parent; text: "You"; font.pixelSize: 54 }
            }
            Voice { x: 260; y: 189; h: 100; live: sc.heard; tone: sc.heard ? Theme.stageOnline : Theme.stageText2 }
            GuideKit.Txt { x: 430; y: 204; text: sc.heard ? "Speaking" : "Silent"; font.pixelSize: 60; color: sc.heard ? Theme.stageText : Theme.stageText2 }
        }
    }

    GuideKit.Floor {}
    GuideDuo {
        id: duo
        anchors.fill: parent
        front: sc.swap(1, [[5300, 0], [9000, 1]])
        hostFace: Component { Chat {} }
        hereFace: Component {
            Item {
                Chat { anchors.fill: parent; visible: sc.step > 0 }
                // The row of the Setup tab.
                GuideKit.Floor {
                    visible: sc.step === 0
                    Rectangle {
                        anchors.centerIn: parent; width: 1640; height: 380; radius: 40
                        color: "#1a242a"; border.color: "#30ffffff"; border.width: 4
                        GuideKit.Txt { x: 80; y: 96; text: "Share microphone"; font.pixelSize: 84; font.weight: Font.DemiBold }
                        GuideKit.Txt { x: 80; y: 220; text: "Talk in the host's games and voice apps"; font.pixelSize: 54; color: Theme.stageText2 }
                        GuideKit.Switch { anchors.right: parent.right; anchors.rightMargin: 80; anchors.verticalCenter: parent.verticalCenter
                                          transformOrigin: Item.Right; scale: 1.7; on: sc.shared }
                    }
                }
                // The notice, and under it the icon that stays.
                Rectangle {
                    visible: sc.muted && sc.t < 13000
                    x: 60; y: 1080 - 60 - 130 - 36 - height; width: note.width + 110; height: 130; radius: 30
                    color: "#f00f1519"; border.color: "#40ffffff"; border.width: 4
                    GuideKit.Txt { id: note; anchors.centerIn: parent; text: "Microphone muted"; font.pixelSize: 62 }
                }
                Rectangle {
                    visible: sc.muted
                    x: 60; y: 1080 - 60 - height; width: 130; height: 130; radius: 34
                    color: "#f00f1519"; border.color: "#40ffffff"; border.width: 4
                    Image { anchors.centerIn: parent; width: 74; height: 74; sourceSize: Qt.size(148, 148); source: "qrc:/res/mic_off.svg" }
                }
            }
        }
    }
    GuideKit.Panel {        // the voice on its way
        visible: sc.talking && !sc.muted && (sc.step === 2 || sc.go < 1)
        readonly property real host: duo.hostBox.x + duo.hostBox.width / 2
        readonly property real here: duo.hereBox.x + duo.hereBox.width / 2
        x: sc.mix(here, host, sc.step === 2 ? 0 : sc.go) - width / 2
        y: 452; width: 210; height: 126; radius: 26
        color: "#0f3942"; border.color: Theme.darkAccent; border.width: 4
        Voice { anchors.centerIn: parent; h: 76 }
    }
}
