import QtQuick

import Theme 1.0

// The Stream settings panel: seven tiles, left and right the tile, up and down its value, A applies with
// a brief reconnect. Facts: StreamSettingsOverlay (render, navLeft…, apply, save, targetLabel),
// StreamSegue's «Applying new settings…».
GuideScene {
    id: sc

    stills: [3200, 7900, 10600]
    readonly property bool open: t >= chordDown(0, 1200) && t < 9800
    readonly property int sel: count([5100, 5700, 6300])
    readonly property bool hdr: t >= 7200
    readonly property bool applying: on(9800, 11600)
    function pressed(s, i) {
        if (s === 0) return chord(0, i, 1200)
        if (s === 1) return i === 0 ? taps([5100, 5700, 6300]) : i === 1 ? taps([7200]) : false
        return taps([9800])
    }

    GuideGame { anchors.fill: parent; k: sc.t / sc.loop }
    // HDR, as far as a picture of it can go: brighter once it is on.
    Rectangle { anchors.fill: parent; visible: sc.t >= 11600; color: "#ffd9a0"; opacity: 0.14 }

    Rectangle {
        visible: sc.open
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - height - 50
        width: 1800; height: 420; radius: 30
        color: "#f00f1519"; border.color: "#40ffffff"; border.width: 2
        GuideKit.Txt { id: head; x: 44; y: 34; text: "Stream settings"; font.pixelSize: 38; font.weight: Font.DemiBold }
        GuideKit.Txt { anchors.left: head.right; anchors.leftMargin: 26; anchors.baseline: head.baseline; text: "Applies to this stream"; color: Theme.stageText2; font.pixelSize: 26 }
        GuideKit.Btn { anchors.right: parent.right; anchors.rightMargin: 44; y: 24; height: 56; px: 26; label: "Global" }
        Row {
            x: 44; y: 112; spacing: 18
            Repeater {
                model: [["Resolution", "3840×2160"], ["Frame rate", "120 FPS"], ["Bitrate", "80 Mbps"], ["HDR", sc.hdr ? "On" : "Off"], ["Frame pacing", "On"], ["Mouse control", "Off"], ["Microphone", "On"]]
                Rectangle {
                    readonly property bool cur: index === sc.sel
                    width: 229; height: 186; radius: 20
                    color: "#12ffffff"; border.color: cur ? Theme.darkAccent : "#26ffffff"; border.width: cur ? 5 : 2
                    GuideKit.Txt { x: 20; y: 20; text: modelData[0]; font.pixelSize: 27; color: parent.cur ? Theme.stageText : Theme.stageText2 }
                    Rectangle {
                        x: 14; y: 66; height: 60; width: val.width + 30; radius: 12; color: "#1fffffff"
                        GuideKit.Txt { id: val; anchors.centerIn: parent; text: modelData[1]; font.family: "JetBrains Mono"; font.pixelSize: 29 }
                    }
                    GuideKit.Txt { x: 20; y: 140; visible: parent.cur; text: "▲ ▼  Change"; font.pixelSize: 26; color: Theme.stageText2 }
                    GuideKit.Dot { visible: index === 3 && sc.hdr; anchors.right: parent.right; anchors.rightMargin: 20; y: 26; color: Theme.stageWarning }
                }
            }
        }
        GuideKit.Txt { x: 44; y: 340; text: sc.hdr ? "1 change · Apply briefly reconnects" : "No changes"; font.pixelSize: 28; color: sc.hdr ? Theme.stageWarning : Theme.stageText2 }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 44; y: 330; spacing: 36
            Repeater {
                model: [["A", "Apply", "Enter"], ["Y", "Save", "S"], ["B", "Cancel", "Esc"]]
                Row { spacing: 14
                    GuideKit.Glyph { key: modelData[0]; kb: modelData[2]; down: modelData[0] === "A" && sc.step === 2 && sc.pressed(2, 0); anchors.verticalCenter: parent.verticalCenter }
                    GuideKit.Txt { text: modelData[1]; anchors.verticalCenter: parent.verticalCenter } }
            }
        }
    }
    Rectangle {
        anchors.fill: parent; visible: sc.applying; color: "#e6060a0d"
        GuideKit.Txt { anchors.centerIn: parent; text: "Applying new settings…"; font.pixelSize: 52 }
    }
}
