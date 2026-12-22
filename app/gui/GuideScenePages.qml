import QtQuick

import Theme 1.0

// The StreamTweak section: its button in Home's dock, the PIN compared on the two screens, the tabs.
// Facts: HostStage's actions, StreamTweakPinDialog, the host's approval («With host management»,
// «Approve», «Deny»), HostSectionScreen._tabs.
GuideScene {
    id: sc

    stills: [2600, 6800, 11600]
    readonly property var tabs: ["DASHBOARD", "SESSIONS", "LIBRARY", "APPS", "SETUP"]
    readonly property var turns: [10100, 11000, 11900, 12700]
    readonly property int tab: Math.min(3, count(turns))
    function pressed(s, i) { return s === 0 ? taps([3300]) : s === 2 ? i === 1 && taps(turns.slice(0, 3)) : false }

    GuideCover { anchors.fill: parent; wide: true; kind: 0; visible: sc.step === 0 }
    Rectangle { anchors.fill: parent; color: "#80060a0d"; visible: sc.step === 0 }
    GuideKit.Floor { visible: sc.step > 0 }
    GuideKit.Frame {
        GuideKit.Txt { visible: sc.step === 0; x: 90; y: 330; text: "Glider"; font.pixelSize: 100; font.weight: Font.DemiBold }
        GuideKit.Panel {
            visible: sc.step === 0
            x: 90; y: 760; width: 1740; height: 210; color: "#e60f1519"
            Row { x: 50; anchors.verticalCenter: parent.verticalCenter; spacing: 22
                GuideKit.Dot { width: 22; height: 22; radius: 11; anchors.verticalCenter: parent.verticalCenter }
                GuideKit.Txt { text: "FOGGY"; font.pixelSize: 52; font.weight: Font.DemiBold } }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 50; anchors.verticalCenter: parent.verticalCenter; spacing: 26
                GuideKit.Btn { label: "Open"; height: 84; px: 36 }
                GuideKit.Btn { label: "Profiles"; height: 84; px: 36 }
                GuideKit.Btn { width: 110; height: 84; hot: sc.t > 1200
                    Image { anchors.centerIn: parent; width: 58; height: 58; source: "qrc:/res/streamtweak_logo.png"; sourceSize: Qt.size(116, 116); mipmap: true } }
                GuideKit.Btn { label: "Options"; height: 84; px: 36 }
            }
        }
        // the first time: the same PIN on the two screens
        Repeater {
            model: sc.step === 1 ? 2 : 0
            GuideKit.Screen {
                id: scr
                readonly property bool host: index === 0
                x: host ? 90 : 1000; y: 250; width: 830; label: host ? "On the host" : "This device"
                Rectangle { anchors.fill: parent; color: scr.host ? "#18324a" : "#0c161a" }
                GuideKit.Panel {
                    anchors.centerIn: parent; width: 690; height: 380; color: scr.host ? "#f0232a30" : "#f0161f25"
                    GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 34; text: scr.host ? "Allow this device?" : "Allow access on FOGGY"; font.pixelSize: 36 }
                    GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 104; text: "4 8 2 7"; font.pixelSize: 92; font.weight: Font.DemiBold; color: Theme.darkAccent }
                    Row {
                        visible: scr.host
                        anchors.horizontalCenter: parent.horizontalCenter; y: 270; spacing: 14
                        GuideKit.Btn { label: "With host management"; px: 26; sel: sc.t > 7600 }
                        GuideKit.Btn { label: "Approve"; px: 26 }
                        GuideKit.Btn { label: "Deny"; px: 26 }
                    }
                    GuideKit.Txt { visible: !scr.host; anchors.horizontalCenter: parent.horizontalCenter; y: 280; color: sc.t > 7900 ? Theme.stageOnline : Theme.stageText2
                                   text: sc.t > 7900 ? "Approved" : "Check it is the same there"; font.pixelSize: 32 }
                }
            }
        }
        // the tabs
        Item {
            visible: sc.step === 2
            width: parent.width; height: parent.height
            Row {
                anchors.horizontalCenter: parent.horizontalCenter; y: 80; spacing: 20
                GuideKit.Glyph { key: "LB"; anchors.verticalCenter: parent.verticalCenter }
                Repeater { model: sc.tabs; GuideKit.Btn { label: modelData; sel: index === sc.tab } }
                GuideKit.Glyph { key: "RB"; down: sc.pressed(2, 1); anchors.verticalCenter: parent.verticalCenter }
            }
            GuideKit.Panel {
                x: 160; y: 230; width: 1600; height: 700
                Column {        // Dashboard
                    visible: sc.tab === 0; x: 60; y: 60; spacing: 56
                    Repeater { model: [["Current link speed", "2.5 Gbps"], ["Auto-activate spatial audio", "On"], ["Windows Update", "Check for updates"]]
                        Item { width: 1480; height: 110
                            GuideKit.Txt { anchors.verticalCenter: parent.verticalCenter; text: modelData[0]; font.pixelSize: 42 }
                            GuideKit.Btn { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; label: modelData[1]; height: 84; px: 34 } } }
                }
                Column {        // Sessions
                    visible: sc.tab === 1; x: 60; y: 50; spacing: 30
                    Repeater { model: [["Glider", "1 h 52 min", "Excellent"], ["Moonrail", "48 min", "Good"], ["Iron Vale", "2 h 05 min", "Excellent"]]
                        Rectangle { width: 1480; height: 176; radius: 18; color: "#12ffffff"
                            GuideKit.Txt { x: 50; anchors.verticalCenter: parent.verticalCenter; text: modelData[0]; font.pixelSize: 44 }
                            GuideKit.Txt { x: 640; anchors.verticalCenter: parent.verticalCenter; text: modelData[1]; color: Theme.stageText2; font.pixelSize: 38 }
                            GuideKit.Txt { x: 1430 - width; anchors.verticalCenter: parent.verticalCenter; text: modelData[2]; font.pixelSize: 38; color: modelData[2] === "Good" ? Theme.stageWarning : Theme.stageOnline } } }
                }
                Row {           // Library
                    visible: sc.tab === 2; x: 60; y: 110; spacing: 34
                    Repeater { model: 5; GuideCover { kind: index; width: 268; height: 400 } }
                }
                GuideKit.Txt { visible: sc.tab === 2; x: 60; y: 560; text: "7 games in the host's list"; color: Theme.stageText2; font.pixelSize: 36 }
                Column {        // Apps
                    visible: sc.tab === 3; x: 60; y: 60; spacing: 50
                    Repeater { model: ["RGB control", "Wallpaper app", "Chat"]
                        Item { width: 1480; height: 120
                            GuideKit.Txt { y: 12; text: modelData; font.pixelSize: 42 }
                            GuideKit.Txt { y: 66; text: "Closed when a stream starts, relaunched when it ends"; color: Theme.stageText2; font.pixelSize: 32 }
                            GuideKit.Switch { x: 1280; anchors.verticalCenter: parent.verticalCenter; on: index < 2 } } }
                }
            }
        }
    }
}
