import QtQuick

import Theme 1.0

/*
 * ── The host and this device, for the Guide's scenes ────────────────────────────────────────────
 *
 * Two screens side by side, the host always on the left. The one where something is happening is large
 * and the other small beside it; they change places as the scene goes (variant C «Primo piano» of
 * docs/mockups/guida/SceneGrandiMockup.qml, Marcello, 22/12/2026).
 *
 * `front` says which: 0 the host, 1 this device, between the two while they change. It is a function of
 * the scene's `t` (GuideScene.swap), like everything else: nothing here animates.
 *
 * `hostFace` and `hereFace` are what is on each screen, drawn 1920 x 1080 whatever size it has.
 */
Item {
    id: duo

    property real front: 1
    property Component hostFace: null
    property Component hereFace: null
    property bool hostLit: true
    property bool hereLit: true
    property string hostName: "Host"
    property string hereName: "This device"
    // Beside the name, after a dot of that tone; "" = nothing.
    property string hostState: ""
    property string hereState: ""
    property color hostTone: Theme.stageOffline
    property color hereTone: Theme.stageOffline

    // The large one at its largest, the room between the two, and the line their middles are on.
    property real maxWidth: 1500
    property real gap: 90
    property real middle: 508
    property real side: 100
    property real nameGap: 32           // from a screen to its name

    readonly property real _big: Math.min(maxWidth, (width - 2 * side - gap) / 1.6)
    function _box(p, left) {
        var w = _big * (0.6 + 0.4 * p), h = w * 9 / 16
        return Qt.rect(left ? side : width - side - w, middle - h / 2, w, h)
    }
    // Where each picture is, in the scene.
    readonly property rect hostBox: _box(1 - front, true)
    readonly property rect hereBox: _box(front, false)

    Repeater {
        model: 2
        Item {
            id: one
            readonly property bool host: index === 0
            readonly property rect box: host ? duo.hostBox : duo.hereBox
            readonly property string state_: host ? duo.hostState : duo.hereState
            x: box.x; y: box.y; width: box.width; height: box.height
            readonly property real back: host ? duo.front : 1 - duo.front       // 1 = the small one

            Rectangle { anchors.fill: parent; anchors.margins: -10; radius: 18; color: "#0a0f12"; border.color: "#46545c"; border.width: 4 }
            Item {
                width: 1920; height: 1080; clip: true
                transformOrigin: Item.TopLeft; scale: one.width / 1920
                Loader {
                    anchors.fill: parent
                    visible: one.host ? duo.hostLit : duo.hereLit
                    sourceComponent: one.host ? duo.hostFace : duo.hereFace
                }
            }
            // The one behind, dimmer. ⚠️ A veil and not `opacity`: that showed the covers' shapes through
            // one another.
            Rectangle { anchors.fill: parent; anchors.margins: -10; radius: 18; color: "#0f1c21"; opacity: 0.28 * one.back }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                y: one.height + duo.nameGap; spacing: 18
                opacity: 1 - 0.28 * one.back
                GuideKit.Txt { text: one.host ? duo.hostName : duo.hereName; font.pixelSize: 38; color: Theme.stageText2 }
                GuideKit.Dot { visible: one.state_ !== ""; width: 18; height: 18; radius: 9; anchors.verticalCenter: parent.verticalCenter
                               color: one.host ? duo.hostTone : duo.hereTone }
                GuideKit.Txt { visible: one.state_ !== ""; text: one.state_; font.pixelSize: 38 }
            }
        }
    }
}
