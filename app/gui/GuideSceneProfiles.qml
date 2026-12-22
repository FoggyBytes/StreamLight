import QtQuick

import Theme 1.0

// Where a setting comes from: Global, the host's profile over it, the game over both. Facts:
// AppSettingsManager.buildPrefs (the cascade), ProfilesPage and GamePage (own values in the accent,
// inherited ones grey, X gives a row back).
GuideScene {
    id: sc

    stills: [2500, 7000, 11800]
    readonly property var rows: ["Resolution", "Frame rate", "Video codec", "HDR"]
    readonly property var layers: [
        { title: "Global",   sub: "Settings",            v: ["1080p", "60 FPS", "Auto", "Off"] },
        { title: "Docked",   sub: "FOGGY's profile",     v: ["4K", "120 FPS", "", ""] },
        { title: "Moonrail", sub: "Per-game settings",   v: ["", "", "AV1", "On"] }
    ]
    readonly property var arrive: [500, 5000, 9500]
    // What the stream uses for row r, with the layers on screen so far.
    function used(r) {
        var v = ""
        for (var l = 0; l < 3; l++) if (t > arrive[l] + 900 && layers[l].v[r] !== "") v = layers[l].v[r]
        return v
    }
    function from(r) {
        var f = -1
        for (var l = 0; l < 3; l++) if (t > arrive[l] + 900 && layers[l].v[r] !== "") f = l
        return f
    }
    function pressed(s, i) { return s === 2 && taps([9400]) }

    GuideKit.Floor {}
    GuideKit.Frame {
        Repeater {
            model: sc.rows
            GuideKit.Txt { x: 80; y: 372 + index * 130; text: modelData; font.pixelSize: 34; color: Theme.stageText2 }
        }
        Repeater {
            model: sc.layers
            GuideKit.Panel {
                id: col
                readonly property int level: index
                readonly property real inn: sc.ramp(sc.arrive[index], sc.arrive[index] + 400)
                x: 360 + index * 370 + 40 * (1 - inn); y: 170; width: 340; height: 720; opacity: inn
                border.color: sc.step === index ? Theme.darkAccent : "#30ffffff"
                GuideKit.Txt { x: 30; y: 30; text: modelData.title; font.pixelSize: 42; font.weight: Font.DemiBold }
                GuideKit.Txt { x: 30; y: 88; text: modelData.sub; font.pixelSize: 27; color: Theme.stageText2 }
                Repeater {
                    model: modelData.v
                    GuideKit.Txt {
                        x: 30; y: 200 + index * 130; font.pixelSize: 38
                        text: modelData === "" ? "·" : modelData
                        color: modelData === "" ? Theme.stageText2 : col.level === 0 ? Theme.stageText : Theme.darkAccent
                    }
                }
            }
        }
        GuideKit.Panel {
            x: 1500; y: 170; width: 340; height: 720; color: "#0f3942"; border.color: "transparent"
            GuideKit.Txt { x: 30; y: 30; text: "The stream"; font.pixelSize: 42; font.weight: Font.DemiBold }
            GuideKit.Txt { x: 30; y: 88; text: "what it uses"; font.pixelSize: 27; color: Theme.stageText2 }
            Repeater {
                model: 4
                GuideKit.Txt {
                    x: 30; y: 200 + index * 130; font.pixelSize: 40; font.weight: Font.DemiBold
                    text: sc.used(index); color: sc.from(index) > 0 ? Theme.darkAccent : Theme.stageText
                }
            }
        }
    }
}
