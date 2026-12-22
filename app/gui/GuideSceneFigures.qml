import QtQuick

import Theme 1.0

// The host's figures in the Card. Facts: OI_HOST_METRICS («Host metrics», not in the Default preset),
// Settings → Overlay (the Card there is the list, A shows or hides a line), HostMetricsPoller (STATS
// once a second); GPU temperature and the VRAM total come from NVIDIA hosts only.
GuideScene {
    id: sc

    stills: [2400, 7200, 11600]
    readonly property bool ticked: t >= 6600
    function pressed(s, i) { return s === 1 && taps([6600]) }
    readonly property int beat: Math.floor(t / 1000)
    readonly property var base: [
        { title: "Stream",      rows: [["Rendered", "119." + (beat % 3 + 6) + " FPS"], ["Bandwidth", "8" + (beat % 4) + ".4 Mbps"]] },
        { title: "Network",     rows: [["Latency", "4 ms"], ["Frame loss", "0.0 %"]] },
        { title: "This device", rows: [["Decode", "1.9 ms"]] }
    ]
    readonly property var host: ({ title: "Host · StreamTweak", rows: [
        ["GPU", (68 + beat * 7 % 6) + " %"], ["Encoder", (31 + beat * 5 % 4) + " %"], ["GPU temp", "64 °C"],
        ["VRAM", "9.8 / 16.0 GB"], ["CPU", (22 + beat * 3 % 7) + " %"], ["Net TX", "8" + (beat % 4) + " Mbps"] ] })

    GuideGame { anchors.fill: parent; visible: sc.step !== 1; k: sc.t / sc.loop }
    GuideKit.Floor { visible: sc.step === 1 }
    GuideCard {
        visible: sc.step !== 1
        x: 44; y: 44; scale: 1.85; transformOrigin: Item.TopLeft
        sections: sc.step === 2 ? sc.base.concat([sc.host]) : sc.base
    }
    GuideKit.Frame {
        visible: sc.step === 1
        GuideKit.Txt { x: 160; y: 130; text: "Settings › Overlay › Card"; font.pixelSize: 44; font.weight: Font.DemiBold }
        GuideKit.Panel {
            x: 160; y: 230; width: 1600; height: 620
            Repeater {
                model: ["Latency", "Frame loss", "Decode", "Host metrics"]
                Rectangle {
                    readonly property bool cur: index === 3
                    readonly property bool lit: index < 3 || sc.ticked
                    x: 40; y: 40 + index * 138; width: 1520; height: 122; radius: 18
                    color: cur ? "#1affffff" : "transparent"; border.color: cur ? Theme.darkAccent : "transparent"; border.width: 5
                    GuideKit.Txt { x: 40; anchors.verticalCenter: parent.verticalCenter; text: modelData; font.pixelSize: 42; opacity: parent.lit ? 1 : 0.45 }
                    GuideKit.Txt { x: 1480 - width; anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 36; opacity: parent.lit ? 1 : 0.45
                                   text: ["4 ms", "0.0 %", "1.9 ms", "GPU 47 %  ·  CPU 18 %"][index] }
                }
            }
        }
    }
}
