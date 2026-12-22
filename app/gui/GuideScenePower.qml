import QtQuick

import Theme 1.0

// The Power window: one row per machine, the host first. Facts: PowerDialog (Keep on, Sleep, Restart,
// Shut down; absent modes are not drawn; «FOGGY sleeps · then this device shuts down»), HomeScreen (this
// device goes only after the host's OK).
GuideScene {
    id: sc

    stills: [2600, 7600, 10800]
    readonly property int hostSel: t < 5400 ? 3 : t < 6200 ? 2 : 1
    readonly property bool open: t > 1000 && t < 9800
    function pressed(s, i) { return s === 0 ? taps([1000]) : s === 1 ? taps([5400, 6200]) : taps([9800]) }

    GuideKit.Floor {}
    GuideDuo {
        anchors.fill: parent
        // The window is on this device; then each screen comes forward as it goes dark.
        front: sc.swap(1, [[9900, 0], [11000, 1]])
        hostName: "FOGGY"
        hostLit: sc.t < 10500;  hostState: hostLit ? "" : "Asleep"
        hereLit: sc.t < 11700;  hereState: hereLit ? "" : "Off"
        hostFace: Component { GuideKit.Desktop {} }
        hereFace: Component {
            Item {
                GuideCover { anchors.fill: parent; wide: true; kind: 0 }
                Rectangle { anchors.fill: parent; color: sc.open ? "#b0060a0d" : "#80060a0d" }
                GuideKit.Txt { visible: !sc.open; x: 130; y: 330; text: "Glider"; font.pixelSize: 150; font.weight: Font.DemiBold }
                GuideKit.Panel {
                    visible: sc.open
                    anchors.centerIn: parent; scale: 1.28; width: 1200; height: 640; radius: 30; color: "#f8161f25"
                    GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 44; text: "Power"; font.pixelSize: 54; font.weight: Font.DemiBold }
                    Repeater {
                        model: ["FOGGY", "This device"]
                        Item {
                            id: line
                            readonly property int sel: index === 0 ? sc.hostSel : 3
                            readonly property bool cur: index === 0 && sc.step === 1
                            x: 60; y: 150 + index * 150; width: 1080; height: 110
                            GuideKit.Txt { anchors.verticalCenter: parent.verticalCenter; text: modelData; font.pixelSize: 38 }
                            Rectangle {
                                x: 270; width: 810; height: 84; anchors.verticalCenter: parent.verticalCenter; radius: 16; color: "#14ffffff"
                                border.color: line.cur ? Theme.darkAccent : "#30ffffff"; border.width: line.cur ? 5 : 2
                                Row {
                                    anchors.centerIn: parent
                                    Repeater {
                                        model: ["Keep on", "Sleep", "Restart", "Shut down"]
                                        Rectangle {
                                            width: 198; height: 66; radius: 12
                                            color: index === line.sel ? Qt.rgba(Theme.darkAccent.r, Theme.darkAccent.g, Theme.darkAccent.b, 0.28) : "transparent"
                                            GuideKit.Txt { anchors.centerIn: parent; text: modelData; font.pixelSize: 32; opacity: index === line.sel ? 1 : 0.65 }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    GuideKit.Txt {
                        anchors.horizontalCenter: parent.horizontalCenter; y: 462; color: Theme.stageText2; font.pixelSize: 34
                        text: "FOGGY " + ["", "sleeps", "restarts", "shuts down"][sc.hostSel] + " · then this device shuts down"
                    }
                    Row { anchors.horizontalCenter: parent.horizontalCenter; y: 536; spacing: 30
                        GuideKit.Btn { label: "Confirm"; width: 230; hot: sc.step === 2 }
                        GuideKit.Btn { label: "Cancel"; width: 230 } }
                }
            }
        }
    }
}
