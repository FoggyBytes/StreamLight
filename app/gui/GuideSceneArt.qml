import QtQuick
import QtQuick.Effects

import Theme 1.0

// Wallpapers, logos and store marks on the host's page. Facts: backend/gameart.h (the host's addresses
// first; without them Steam by the exact name, if allowed; else the blurred cover), AppsScreen.storeMap
// and _storeIcon (the marks come from StreamTweak only).
GuideScene {
    id: sc

    stills: [2500, 7200, 11600]
    readonly property var games: [ { name: "Moonrail", kind: 3, store: "steam" }, { name: "Tidewater", kind: 1, store: "epic" },
                                   { name: "Iron Vale", kind: 2, store: "gog" }, { name: "Neon Drift", kind: 5, store: "xbox" } ]
    readonly property int cur: step < 2 ? 0 : count([10000, 11000, 12000])
    readonly property bool art: step > 0

    GuideCover {
        id: back
        anchors.fill: parent; wide: true; kind: sc.games[sc.cur].kind
        layer.enabled: !sc.art
        layer.effect: MultiEffect { blurEnabled: true; blur: 1.0; blurMax: 64; autoPaddingEnabled: false }
    }
    Rectangle { anchors.fill: parent; color: sc.art ? "#40060a0d" : "#90060a0d" }
    GuideKit.Frame {
        Row {
            x: 90; y: 250; spacing: 30
            GuideKit.Txt {
                text: sc.art ? sc.games[sc.cur].name.toUpperCase() : sc.games[sc.cur].name
                font.pixelSize: sc.art ? 120 : 72; font.weight: Font.DemiBold; font.letterSpacing: sc.art ? 12 : 0
                opacity: sc.step === 1 ? sc.ramp(4900, 5400) : 1
            }
        }
        Row {
            x: 94; y: 430; spacing: 20; visible: sc.step === 2
            Image { width: 60; height: 60; source: "qrc:/res/store_" + sc.games[sc.cur].store + ".svg"; sourceSize: Qt.size(120, 120); fillMode: Image.PreserveAspectFit }
            GuideKit.Txt { text: "6 h total"; color: Theme.stageText2; font.pixelSize: 38; anchors.verticalCenter: parent.verticalCenter }
        }
        Repeater {
            model: sc.games
            GuideCover {
                kind: modelData.kind; width: 220; height: 320; x: 90 + index * 256; y: 620
                Rectangle { visible: index === sc.cur; anchors.fill: parent; anchors.margins: -9; radius: 22; color: "transparent"; border.color: Theme.darkAccent; border.width: 5 }
            }
        }
    }
}
