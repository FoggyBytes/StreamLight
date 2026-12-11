import Theme 1.0
import QtQuick 2.15

/*
 * The number keypad INSIDE a popup (S28, 04/12/2026, variant E of docs/mockups/serie/personalizza).
 * Marcello: «farei uscire col pad la tastiera, magari come solo tastierino numerico». The custom
 * resolution and frame rate popups show it in place of their buttons when they are opened from the
 * pad; it is the on-screen keyboard's number mode (VirtualKeyboard, 789 / 456 / 123 / ⌫ 0 Done),
 * drawn with the same keys, but part of the popup instead of a panel of its own.
 *
 * It types into `target` (a TextField that does NOT have the focus: the owner keeps the focus on
 * an item of its own and hands the keys here with handleKey). A selection is replaced by the first
 * digit, as on a real keyboard. The owner draws the field's cursor itself (Material shows its own
 * only with the focus on the field), as VirtualKeyboard does for its fields.
 */
Item {
    id: pad

    property Item target: null
    // The word on the last key: «Next» while another field follows, else the popup's verb.
    property string doneLabel: qsTr("Done")
    signal done()
    // After every change it makes to the text (insert/remove raise no textEdited).
    signal edited()

    readonly property real _k: Theme.k
    function _m(n) { return Math.round(n * _k) }
    readonly property int keyW: _m(104)
    readonly property int keyH: _m(50)
    readonly property int gap: _m(8)

    implicitWidth: 3 * keyW + 2 * gap
    implicitHeight: 4 * keyH + 3 * gap

    readonly property var _keys: [ "7", "8", "9", "4", "5", "6", "1", "2", "3", "bksp", "0", "done" ]
    // The cursor, by index in _keys. It starts on «4», where the on-screen keyboard starts.
    property int cur: 3
    property int _flash: -1
    Timer { id: flashTimer; interval: 120; onTriggered: pad._flash = -1 }

    function reset() { cur = 3; _flash = -1 }

    function press(i) {
        _flash = i; flashTimer.restart()
        act(_keys[i])
    }
    function act(k) {
        if (k === "done") { done(); return }
        var t = target
        if (!t) return
        var p = t.cursorPosition, s0 = t.selectionStart, s1 = t.selectionEnd
        if (k === "bksp") {
            if (s1 > s0) { t.remove(s0, s1); t.cursorPosition = s0 }
            else if (p > 0) { t.remove(p - 1, p); t.cursorPosition = p - 1 }
            edited()
            return
        }
        if (s1 > s0) { t.remove(s0, s1); p = s0 }
        // insert() goes through the field's validator: a digit it refuses changes nothing.
        var before = t.length
        t.insert(p, k)
        t.cursorPosition = p + (t.length - before)
        edited()
    }

    function _move(dc, dr) {
        var c = cur % 3 + dc, r = Math.floor(cur / 3) + dr
        if (c < 0 || c > 2 || r < 0 || r > 3) return
        cur = r * 3 + c
    }

    /*
     * The keys the owner hands over. Returns whether they were taken.
     *   D-pad (and Tab / Shift+Tab, the pad's down / up in Settings, §89.19)  move the cursor
     *   A — Return / Enter / Space with no scan code                          press the key
     *   X (Key_Menu), Backspace                                               delete
     *   Start (F18), a real Return / Enter                                    done
     *   0-9 on a real keyboard                                                type
     */
    function handleKey(event) {
        var k = event.key
        if (k === Qt.Key_Left)  { _move(-1, 0); return true }
        if (k === Qt.Key_Right) { _move(1, 0);  return true }
        if (k === Qt.Key_Up || k === Qt.Key_Backtab) { _move(0, -1); return true }
        if (k === Qt.Key_Down)  { _move(0, 1);  return true }
        if (k === Qt.Key_Tab)   { _move(0, (event.modifiers & Qt.ShiftModifier) ? -1 : 1); return true }
        if (k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Space) {
            // A real Enter finishes; the pad's A (no scan code) presses the key under the cursor.
            if (event.nativeScanCode !== 0 && k !== Qt.Key_Space) done()
            else press(cur)
            return true
        }
        if (k === Qt.Key_Menu || k === Qt.Key_Backspace) { act("bksp"); return true }
        if (k === Qt.Key_F18) { done(); return true }
        if (event.text.length === 1 && event.text >= "0" && event.text <= "9") { act(event.text); return true }
        return false
    }

    Repeater {
        model: pad._keys
        Rectangle {
            readonly property bool _cur: index === pad.cur
            readonly property bool _fl: index === pad._flash
            readonly property bool _isDone: modelData === "done"
            x: (index % 3) * (pad.keyW + pad.gap)
            y: Math.floor(index / 3) * (pad.keyH + pad.gap)
            width: pad.keyW
            height: pad.keyH
            radius: pad._m(8)
            // The on-screen keyboard's glass keys: a wash under the hairline, the accent's tint for
            // the cursor and for Done, a deeper tint on a press — never a solid accent.
            color: _fl ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.38)
                 : _cur || _isDone ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.14)
                 : modelData === "bksp" ? Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.12)
                 : Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
            border.width: _cur ? 0 : 1
            border.color: Theme.lineHigh
            FocusGlow { anchors.fill: parent; radius: parent.radius; visible: parent._cur }
            scale: _fl && !Theme.reduceAnimations ? 0.94 : 1
            Behavior on scale { NumberAnimation { duration: Theme.motionFast } }
            Text {
                anchors.centerIn: parent
                text: modelData === "bksp" ? "⌫" : parent._isDone ? pad.doneLabel : modelData
                color: parent._isDone && !parent._fl ? Theme.inkText : Theme.text
                font.family: Theme.family
                font.pixelSize: parent._isDone ? Theme.pxSmall : Theme.pxTitle
                font.bold: parent._isDone
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: { pad.cur = index; pad.press(index) }
            }
        }
    }
}
