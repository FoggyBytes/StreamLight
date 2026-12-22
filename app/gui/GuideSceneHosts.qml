import QtQuick

import Theme 1.0

// Home: the hosts on the shoulders, the host's profiles on the triggers, the list of profiles from the
// chip in the dock. Facts: HomeScreen.navRoot and _selectTab (the strip goes round, «Add a host»
// included), HostStage._onChip, ProfileListPopup.
GuideScene {
    id: sc

    stills: [2100, 6900, 11400]
    readonly property var hosts: [ { name: "FOGGY", kind: 0, ago: "2 h ago · 14 h total" },
                                   { name: "ATTIC", kind: 3, ago: "yesterday · 31 h total" } ]
    readonly property var profiles: [ { name: "Global",   sum: "1080p · 60 FPS · Auto codec" },
                                      { name: "Docked",   sum: "4K · 120 FPS · AV1" },
                                      { name: "Handheld", sum: "1080p · 120 FPS · HEVC" } ]
    readonly property int host: on(1500, 3100) ? 1 : 0
    readonly property bool listOpen: on(10000, 12200)
    readonly property int row: t < 11100 ? 1 : 2
    readonly property int profile: t < 5400 ? 0 : t < 6500 ? 1 : t < 7700 ? 2 : t < 12200 ? 1 : 2
    function pressed(s, i) {
        if (s === 0) return i === 1 ? taps([1500]) : taps([3100])
        if (s === 1) return i === 1 ? taps([5400, 6500]) : taps([7700])
        return taps([10000, 12200])
    }

    GuideCover { anchors.fill: parent; wide: true; kind: sc.hosts[sc.host].kind }
    Rectangle { anchors.fill: parent; color: "#70060a0d" }
    GuideKit.Frame {
        // the strip of hosts
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 60; spacing: 26
            GuideKit.Glyph { key: "LB"; down: sc.pressed(0, 0); anchors.verticalCenter: parent.verticalCenter }
            Repeater {
                model: ["FOGGY", "ATTIC", "+ Add a host"]
                GuideKit.Btn { label: modelData; sel: index === sc.host }
            }
            GuideKit.Glyph { key: "RB"; down: sc.pressed(0, 1); anchors.verticalCenter: parent.verticalCenter }
        }
        Column {
            x: 90; y: 330; spacing: 14
            GuideKit.Txt { text: ["Glider", "", "", "Moonrail"][sc.hosts[sc.host].kind]; font.pixelSize: 96; font.weight: Font.DemiBold }
            GuideKit.Txt { text: "Last played " + sc.hosts[sc.host].ago; font.pixelSize: 32; color: Theme.stageText2 }
            Item { width: 1; height: 12 }
            Row { spacing: 22; GuideKit.Btn { label: "Play" } GuideKit.Btn { label: "Desktop" } }
        }
        // the dock
        GuideKit.Panel {
            x: 90; y: 800; width: 1740; height: 200; color: "#e60f1519"
            Row {
                x: 44; anchors.verticalCenter: parent.verticalCenter; spacing: 22
                GuideKit.Dot { width: 20; height: 20; radius: 10; anchors.verticalCenter: parent.verticalCenter }
                GuideKit.Txt { text: sc.hosts[sc.host].name; font.pixelSize: 48; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                x: 400; anchors.verticalCenter: parent.verticalCenter; spacing: 18
                GuideKit.Glyph { key: "LT"; down: sc.pressed(1, 0); anchors.verticalCenter: parent.verticalCenter }
                GuideKit.Btn {
                    width: 210; label: sc.host === 0 ? sc.profiles[sc.profile].name : "Global"
                    hot: sc.step === 2 && !sc.listOpen; sel: sc.step === 1
                }
                GuideKit.Glyph { key: "RT"; down: sc.pressed(1, 1); anchors.verticalCenter: parent.verticalCenter }
                GuideKit.Txt { text: sc.host === 0 ? sc.profiles[sc.profile].sum : sc.profiles[0].sum; color: Theme.stageText2; anchors.verticalCenter: parent.verticalCenter }
            }
            GuideKit.Btn { anchors.right: parent.right; anchors.rightMargin: 44; anchors.verticalCenter: parent.verticalCenter; label: "Open" }
        }
        // the list
        GuideKit.Panel {
            visible: sc.listOpen
            x: 470; y: 420; width: 760; height: 360; color: "#f5141d22"; radius: 24
            Repeater {
                model: sc.profiles
                Rectangle {
                    x: 14; y: 14 + index * 112; width: 732; height: 108; radius: 14
                    color: index === sc.row ? Qt.rgba(Theme.darkAccent.r, Theme.darkAccent.g, Theme.darkAccent.b, 0.20) : "transparent"
                    border.color: index === sc.row ? Theme.darkAccent : "transparent"; border.width: 4
                    GuideKit.Txt { x: 26; y: 16; text: modelData.name; font.pixelSize: 34 }
                    GuideKit.Txt { x: 26; y: 60; text: modelData.sum; font.pixelSize: 27; color: Theme.stageText2 }
                    GuideKit.Dot { visible: index === 1; anchors.right: parent.right; anchors.rightMargin: 28; anchors.verticalCenter: parent.verticalCenter; color: Theme.darkAccent }
                }
            }
        }
    }
}
