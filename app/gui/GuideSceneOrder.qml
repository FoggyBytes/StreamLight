import QtQuick

import Theme 1.0

// The library's order: Start goes A-Z, Custom, Last launched; in Custom — and only there — the right
// stick's click picks a cover up. Facts: AppsScreen.cycleSort, _canMove, carryAlong, cancelCarry.
GuideScene {
    id: sc

    stills: [2500, 6500, 12400]
    readonly property var orders: [ [6, 0, 4, 2, 3, 5, 1], [0, 3, 1, 2, 5, 4, 6], [3, 1, 0, 5, 6, 2, 4] ]
    readonly property var names: ["A-Z", "Custom", "Last launched"]
    readonly property var turns: [1000, 2000, 3000, 4000]
    readonly property int turn: count(turns)
    readonly property int mode: turn % 3
    readonly property bool carried: on(5700, 11900)
    readonly property var moves: [9900, 10700]
    function pressed(s, i) {
        if (s === 0) return taps(turns)
        if (s === 1) return taps([5700])
        return i === 0 ? taps(moves) : taps([11900])
    }
    // Where a game stands: from its place in the last order to its place in this one, then the moves.
    function place(kind) {
        if (step < 2) {
            var was = orders[(turn + 2) % 3].indexOf(kind)
            var is = orders[mode].indexOf(kind)
            return turn === 0 ? is : mix(was, is, ramp(turns[turn - 1], turns[turn - 1] + 350))
        }
        var at = orders[1].indexOf(kind), p = at
        for (var m = 0; m < 2; m++) {
            var from = 2 - m, go = ramp(moves[m], moves[m] + 250)
            if (at === 2) p -= go                       // the one in hand, one place left at a time
            else if (at === from - 1) p += go           // the one it passes
        }
        return p
    }

    GuideCover { anchors.fill: parent; wide: true; kind: 1 }
    Rectangle { anchors.fill: parent; color: "#a8060a0d" }
    GuideKit.Frame {
        GuideKit.Txt { x: 90; y: 150; text: "GAMES"; font.pixelSize: 40; font.weight: Font.DemiBold }
        GuideKit.Btn { x: 1830 - width; y: 140; label: "Order: " + sc.names[sc.mode]; sel: true }
        Repeater {
            model: 7
            GuideCover {
                readonly property bool held: sc.carried && sc.orders[1].indexOf(index) === 2
                kind: index
                width: 226; height: 330
                x: 90 + sc.place(index) * 250; y: 380 - (held ? 46 * sc.ramp(5700, 5950) : 0)
                z: held ? 2 : 0
                scale: held ? 1.08 : 1
                Rectangle {
                    visible: sc.orders[1].indexOf(index) === 2 && sc.step > 0
                    anchors.fill: parent; anchors.margins: -9; radius: 22
                    color: "transparent"; border.color: Theme.darkAccent; border.width: 5
                }
            }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; y: 860; spacing: 60
            visible: sc.step > 0
            Repeater {
                model: sc.carried ? [["DPADX", "Move", "◀ ▶"], ["A", "Put down", "Enter"], ["B", "Cancel", "Esc"]] : [["START", "Order: Custom", "P"], ["RS", "Move", "M"]]
                Row {
                    spacing: 18
                    GuideKit.Glyph { key: modelData[0]; kb: modelData[2]; anchors.verticalCenter: parent.verticalCenter }
                    GuideKit.Txt { text: modelData[1]; font.pixelSize: 34; anchors.verticalCenter: parent.verticalCenter }
                }
            }
        }
    }
}
