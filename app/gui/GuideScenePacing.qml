import QtQuick

import Theme 1.0

// Three ways to keep motion even, as frames against the screen's refreshes. Facts: the rows of
// Settings → Video: Frame pacing needs V-Sync; Fractional V-Sync holds each frame for whole refreshes
// (72 FPS on 144 Hz) and needs Frame pacing; VRR needs a variable-refresh display and V-Sync, and
// turns Fractional V-Sync off.
GuideScene {
    id: sc

    stills: [2200, 6700, 11200]
    readonly property real tt: t - (step === 0 ? 0 : cuts[step - 1])
    readonly property real shift: t / 1000 * 130                  // the strip runs left
    readonly property real beat: 220                              // one frame
    // How late frame n arrives, always the same for the same n.
    function late(n) { var v = Math.sin(n * 12.9898) * 43758.5453; return (v - Math.floor(v)) * 96 }
    function arrives(n) { return n * beat + late(n) }

    GuideKit.Floor {}
    GuideKit.Frame {
        GuideKit.Txt {
            x: 90; y: 110; font.pixelSize: 44; font.weight: Font.DemiBold
            text: ["60 FPS on a 60 Hz screen", "72 FPS on a 144 Hz screen", "A variable-refresh screen"][sc.step]
        }
        GuideKit.Txt { x: 90; y: 262; text: "Frames arrive"; color: Theme.stageText2; font.pixelSize: 32 }
        GuideKit.Txt { x: 90; y: 532; text: "You see"; color: Theme.stageText2; font.pixelSize: 32 }
        GuideKit.Txt { x: 90; y: 812; text: "Screen refreshes"; color: Theme.stageText2; font.pixelSize: 32 }
        Item {
            x: 420; y: 200; width: 1410; height: 760; clip: true
            // the refreshes
            Repeater {
                model: sc.step === 1 ? 24 : 13
                Rectangle {
                    readonly property real gap: sc.step === 1 ? sc.beat / 2 : sc.beat
                    readonly property int n: Math.floor(sc.shift / gap) + index
                    x: (sc.step === 2 ? sc.arrives(n) : n * gap + 110) - sc.shift
                    y: 270; width: 4; height: 400; radius: 2
                    color: sc.step === 2 ? Theme.darkAccent : "#66ffffff"
                }
            }
            Repeater {
                model: 9
                Item {
                    readonly property int n: Math.floor(sc.shift / sc.beat) + index - 1
                    readonly property color tone: ["#5ab6f0", "#8ad4c0", "#e8b04a", "#d98a6a"][((n % 4) + 4) % 4]
                    Rectangle { x: sc.arrives(parent.n) - sc.shift; y: 20; width: 96; height: 120; radius: 14; color: parent.tone }
                    // Shown from a refresh to the next frame's: even in the first two, as they come in the third.
                    Rectangle {
                        x: (sc.step === 2 ? sc.arrives(parent.n) : parent.n * sc.beat + 110) - sc.shift + 4
                        y: 290; height: 120; radius: 8; color: parent.tone
                        width: (sc.step === 2 ? sc.arrives(parent.n + 1) - sc.arrives(parent.n) : sc.beat) - 6
                    }
                }
            }
        }
    }
}
