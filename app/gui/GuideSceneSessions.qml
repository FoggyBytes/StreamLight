import QtQuick

import Theme 1.0

// A session's report. Facts: SessionsTab (A opens the timeline, the right stick moves the cursor),
// SessionReport (the four checks), sessionfmt.gradeName (Excellent, Good, Poor).
GuideScene {
    id: sc

    stills: [3000, 7600, 11500]
    readonly property real cursor: 0.12 + 0.70 * ramp(10400, 12600)
    stickX: on(10400, 11800) ? 0.9 : 0
    function pressed(s, i) { return s === 2 ? (i === 0 ? taps([9400]) : stickX > 0.3) : false }
    function wave(u) { return 0.30 + 0.10 * Math.sin(u * 23) + 0.06 * Math.sin(u * 61) + (u > 0.57 && u < 0.64 ? 0.38 : 0) }

    GuideKit.Floor {}
    GuideKit.Frame {
        // the history
        Repeater {
            model: [["Glider", "Today, 21:04", "1 h 52 min", 0, 1], ["Moonrail", "Yesterday, 22:10", "48 min", 3, 2], ["Iron Vale", "Sunday, 17:30", "2 h 05 min", 2, 1]]
            GuideKit.Panel {
                readonly property real inn: sc.ramp(400 + index * 350, 800 + index * 350)
                x: 90 - 60 * (1 - inn); y: 150 + index * 250; width: 720; height: 220; opacity: inn
                color: index === 0 ? "#0f3942" : "#1a242a"; border.color: index === 0 && sc.step < 2 ? Theme.darkAccent : "#30ffffff"
                GuideCover { x: 24; y: 24; width: 120; height: 172; kind: modelData[3]; named: false }
                GuideKit.Txt { x: 174; y: 32; text: modelData[0]; font.pixelSize: 42; font.weight: Font.DemiBold }
                GuideKit.Txt { x: 174; y: 92; text: modelData[1] + "  ·  " + modelData[2]; color: Theme.stageText2 }
                Row { x: 174; y: 146; spacing: 14
                    GuideKit.Dot { anchors.verticalCenter: parent.verticalCenter; color: modelData[4] === 1 ? Theme.stageOnline : Theme.stageWarning }
                    GuideKit.Txt { text: modelData[4] === 1 ? "Excellent" : "Good"; color: modelData[4] === 1 ? Theme.stageOnline : Theme.stageWarning } }
            }
        }
        // the report
        GuideKit.Panel {
            visible: sc.step > 0
            x: 870; y: 150; width: 960; height: 720
            Row { x: 50; y: 44; spacing: 20
                GuideKit.Txt { text: "Glider"; font.pixelSize: 54; font.weight: Font.DemiBold }
                GuideKit.Txt { text: "Excellent"; font.pixelSize: 40; color: Theme.stageOnline; anchors.verticalCenter: parent.verticalCenter; opacity: sc.step === 1 ? sc.ramp(7000, 7300) : 1 } }
            Grid {
                visible: sc.step === 1
                x: 50; y: 160; columns: 2; spacing: 26
                Repeater {
                    model: [["Frame drops", "0.02 %"], ["RTT", "1.4 ms"], ["Host latency", "3.1 ms"], ["Late frames", "0.4 %"]]
                    Rectangle {
                        width: 416; height: 230; radius: 18; color: "#12ffffff"; opacity: sc.ramp(5000 + index * 450, 5350 + index * 450)
                        GuideKit.Txt { x: 34; y: 34; text: modelData[0]; color: Theme.stageText2; font.pixelSize: 34 }
                        GuideKit.Txt { x: 34; y: 96; text: modelData[1]; font.pixelSize: 58 }
                        GuideKit.Dot { x: 34; y: 184; width: 20; height: 20; radius: 10 }
                    }
                }
            }
            Item {
                visible: sc.step === 2
                x: 50; y: 170; width: 860; height: 480
                GuideKit.Txt { text: "Host frame latency"; color: Theme.stageText2; font.pixelSize: 34 }
                Repeater {
                    model: 86
                    Rectangle { x: index * 10; width: 7; radius: 3; height: 340 * sc.wave(index / 86); y: 440 - height
                                color: index / 86 > 0.57 && index / 86 < 0.64 ? Theme.stageWarning : Theme.darkAccent; opacity: 0.85 }
                }
                Rectangle { x: 860 * sc.cursor; y: 60; width: 4; height: 380; color: "white" }
                GuideKit.Panel {
                    x: Math.max(0, Math.min(860 - width, 860 * sc.cursor - width / 2)); y: 50; width: 330; height: 72; color: "#f0101619"
                    GuideKit.Txt { anchors.centerIn: parent; text: "21:" + ("0" + Math.floor(4 + sc.cursor * 55)).slice(-2) + "  ·  " + (sc.wave(sc.cursor) * 10).toFixed(1) + " ms"; font.pixelSize: 32 }
                }
            }
        }
    }
}
