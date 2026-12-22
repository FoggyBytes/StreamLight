import QtQuick

import Theme 1.0

// The two ways out of a stream, seen on both screens. Facts: Session::requestEnd (Quit asks the host to
// close the app, Pause never does), Home's «Streaming now» with Resume in place of Play.
GuideScene {
    id: sc

    stills: [3900, 7200, 12000]
    readonly property real paused: chordDown(0, 1200) + 200
    readonly property real ended: chordDown(2, 9600) + 200
    readonly property bool streaming: t < paused || on(6100, ended)
    readonly property bool gameOpen: t < ended + 1000
    function pressed(s, i) { return s === 0 ? chord(0, i, 1200) : s === 1 ? taps([6000]) : chord(2, i, 9600) }

    GuideKit.Floor {}
    GuideDuo {
        anchors.fill: parent
        // What the stream leaves behind is on the host: it comes forward once this device is back Home.
        front: sc.swap(1, [[sc.paused + 800, 0], [4700, 1], [sc.ended + 400, 0]])
        hostState: sc.gameOpen ? "Glider is open" : "Glider was closed"
        hostTone: sc.gameOpen ? Theme.stageOnline : Theme.stageOffline
        hostFace: Component {
            Item {
                GuideKit.Desktop { visible: !sc.gameOpen }
                GuideGame { visible: sc.gameOpen; width: 1920; height: 1080; k: sc.t / sc.loop }
            }
        }
        hereFace: Component {
            Item {
                GuideGame { visible: sc.streaming; width: 1920; height: 1080; k: sc.t / sc.loop }
                Item {      // Home
                    anchors.fill: parent; visible: !sc.streaming
                    GuideCover { anchors.fill: parent; wide: true; kind: 0 }
                    Rectangle { anchors.fill: parent; color: "#90060a0d" }
                    Column {
                        x: 130; anchors.verticalCenter: parent.verticalCenter; spacing: 28
                        Row { visible: sc.gameOpen; spacing: 22
                            GuideKit.Dot { width: 28; height: 28; radius: 14; anchors.verticalCenter: parent.verticalCenter }
                            GuideKit.Txt { text: "Streaming now"; color: Theme.stageOnline; font.pixelSize: 54 } }
                        GuideKit.Txt { visible: !sc.gameOpen; text: "Last played just now"; color: Theme.stageText2; font.pixelSize: 54 }
                        GuideKit.Txt { text: "Glider"; font.pixelSize: 150; font.weight: Font.DemiBold }
                        GuideKit.Btn { label: sc.gameOpen ? "Resume" : "Play"; hot: true; height: 124; width: 420; radius: 26; px: 54 }
                    }
                }
            }
        }
    }
}
