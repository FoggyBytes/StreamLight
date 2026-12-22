import QtQuick

import StreamingPreferences 1.0
import Theme 1.0

// The Bar and the Card, one at a time, and what a red figure says. Facts: Session::togglePerfOverlay,
// FFmpegVideoDecoder::overlayThresholds and overlayWarnings (only the Default preset's lines are ever
// red: loss from 1 %, latency over 60 ms, decoding longer than a frame).
GuideScene {
    id: sc

    stills: [3400, 7200, 11600]
    readonly property bool bar: t >= chordDown(0, 1200) && t < chordDown(1, 5000)
    readonly property bool card: t >= chordDown(1, 5000)
    readonly property bool bad: t >= 9900
    function pressed(s, i) { return s === 0 ? chord(0, i, 1200) : s === 1 ? chord(1, i, 5000) : false }

    GuideGame { anchors.fill: parent; k: sc.t / sc.loop }

    Rectangle {
        visible: sc.bar
        anchors.horizontalCenter: parent.horizontalCenter
        y: 40; height: 84; width: barRow.width + 64; radius: 42
        color: "#eb0f1519"; border.color: "#40ffffff"; border.width: 2
        Row {
            id: barRow
            anchors.centerIn: parent; spacing: 30
            GuideKit.Dot { width: 18; height: 18; radius: 9; anchors.verticalCenter: parent.verticalCenter }
            Repeater {
                model: [["FPS", "119.8"], ["Bandwidth", "82.4 Mbps"], ["Network", "4 ms"], ["Decode", "1.9 ms"], ["Frame loss", "0.0 %"]]
                Row {
                    spacing: 14
                    GuideKit.Txt { text: modelData[0]; color: Theme.stageText2; font.pixelSize: 28; anchors.verticalCenter: parent.verticalCenter }
                    GuideKit.Txt { text: modelData[1]; font.family: "JetBrains Mono"; font.pixelSize: 31; anchors.verticalCenter: parent.verticalCenter }
                }
            }
        }
    }
    GuideCard {
        readonly property bool atRight: StreamingPreferences.overlayPosition === StreamingPreferences.OVP_TOP_RIGHT
        visible: sc.card
        scale: 1.9; transformOrigin: atRight ? Item.TopRight : Item.TopLeft
        x: atRight ? parent.width - width - 44 : 44; y: 44
        sections: [
            { title: "Stream",      rows: [["Rendered", sc.bad ? "117.2 FPS" : "119.8 FPS"], ["Bandwidth", "82.4 Mbps"]] },
            { title: "Network",     rows: [["Latency", sc.bad ? "71 ms" : "4 ms", sc.bad], ["Frame loss", sc.bad ? "1.8 %" : "0.0 %", sc.bad]] },
            { title: "This device", rows: [["Decode", "1.9 ms"]] }
        ]
    }
}
