import QtQuick

import Theme 1.0

// PyroWave: every frame coded on its own, so a lost packet blurs part of one; hundreds of Mbps on a
// cable; the test in the host's Options. Facts: the codec's notice in Settings → Video,
// PyroWaveTestDialog (network, then decoder, then «Use N Mbps»), menuItemsFor (where the test is).
GuideScene {
    id: sc

    stills: [3500, 7300, 12200]
    function pressed(s, i) { return false }
    readonly property int shown: Math.min(8, Math.floor(linear(300, 3000) * 8.99))

    GuideKit.Floor {}
    GuideKit.Frame {
        // 1 — the same loss, two codecs
        Item {
            anchors.fill: parent; visible: sc.step === 0
            Repeater {
                model: 2
                Item {
                    id: lane
                    readonly property bool pyro: index === 1
                    y: 170 + index * 400
                    GuideKit.Txt { x: 90; text: lane.pyro ? "PyroWave" : "Other codecs"; font.pixelSize: 40; font.weight: Font.DemiBold }
                    Repeater {
                        model: 8
                        Item {
                            readonly property bool hurt: lane.pyro ? index === 3 : index >= 3 && index < 6
                            visible: index < sc.shown
                            x: 90 + index * 220; y: 76; width: 204; height: 204
                            GuideCover { anchors.fill: parent; kind: 4; named: false; radius: 12 }
                            Repeater {      // damage: blocks out of place, or one soft patch
                                model: parent.hurt ? (lane.pyro ? 1 : 7) : 0
                                Rectangle {
                                    x: lane.pyro ? 100 : (index * 53) % 160; y: lane.pyro ? 96 : (index * 71) % 160
                                    width: lane.pyro ? 88 : 48; height: lane.pyro ? 88 : 34; radius: lane.pyro ? 30 : 0
                                    color: lane.pyro ? "#b0a8996a" : ["#d6452f7a", "#d62f8f5a", "#d6c04a7a"][index % 3]
                                }
                            }
                        }
                    }
                    GuideKit.Txt { visible: sc.shown > 3; x: 90 + 3 * 220; y: 290; text: "packet lost"; font.pixelSize: 28; color: Theme.stageDanger }
                }
            }
        }
        // 2 — what it asks of the network
        Item {
            anchors.fill: parent; visible: sc.step === 1
            Repeater {
                model: [["Other codecs", "tens of Mbps", 0.10, "#5ab6f0"], ["PyroWave", "hundreds of Mbps", 0.86, Theme.darkAccent]]
                Item {
                    y: 230 + index * 230
                    GuideKit.Txt { x: 90; text: modelData[0]; font.pixelSize: 42; font.weight: Font.DemiBold }
                    Rectangle { x: 90; y: 74; width: 1740; height: 74; radius: 16; color: "#14ffffff" }
                    Rectangle { x: 90; y: 74; width: 1740 * modelData[2] * sc.ramp(4700, 5900); height: 74; radius: 16; color: modelData[3] }
                    GuideKit.Txt { anchors.right: parent.left; anchors.rightMargin: -1830; text: modelData[1]; font.pixelSize: 34; color: Theme.stageText2 }
                }
            }
            Row {
                x: 90; y: 760; spacing: 40
                Repeater {
                    model: ["Wired network", "Vibeshine or Vibepollo host"]
                    Row { spacing: 16
                        GuideKit.Dot { anchors.verticalCenter: parent.verticalCenter }
                        GuideKit.Txt { text: modelData; font.pixelSize: 36 } }
                }
            }
        }
        // 3 — the test
        GuideKit.Panel {
            visible: sc.step === 2
            x: 410; y: 190; width: 1100; height: 700; radius: 30
            GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 50; text: "Test PyroWave on FOGGY"; font.pixelSize: 48; font.weight: Font.DemiBold }
            Repeater {
                model: [["Network", "up to 1400 Mbps", 9200, 10400], ["Decoder", "1.2 ms per frame", 10400, 11300]]
                Item {
                    x: 80; y: 180 + index * 160
                    GuideKit.Txt { text: modelData[0]; font.pixelSize: 38 }
                    GuideKit.Txt { x: 940 - width; text: sc.t > modelData[3] ? modelData[1] : ""; font.pixelSize: 34; color: Theme.stageText2 }
                    Rectangle { y: 66; width: 940; height: 16; radius: 8; color: "#1fffffff" }
                    Rectangle { y: 66; width: 940 * sc.linear(modelData[2], modelData[3]); height: 16; radius: 8; color: Theme.darkAccent }
                }
            }
            GuideKit.Btn { visible: sc.t > 11500; anchors.horizontalCenter: parent.horizontalCenter; y: 550; height: 84; px: 36; label: "Use 820 Mbps"; hot: true }
        }
    }
}
