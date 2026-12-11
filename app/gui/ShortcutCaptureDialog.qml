import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3
import ShortcutManager 1.0

/*
 * Rebind a keyboard shortcut as toggleable modifiers + a single key. Modifiers are toggles
 * (Ctrl/Alt/Shift, at least two required) rather than physically held, and the key is captured
 * on its own — so there's no live-combo modifier race and Shift never mutates digits/punctuation.
 * The key binds by hardware scan code, so it works on any keyboard layout.
 *
 * S36 (08/12/2026, Marcello): on the app's popup (NavigableDialog), as the pad's
 * (GamepadCaptureDialog, S35) — title «Rebind <action>», the rule on one line, Ctrl / Alt / Shift
 * as switches, the key box, short warnings in red, Save | Cancel. The MODIFIERS / KEY headings
 * and the «Keep at least two modifiers» line went: the switches never let fewer than two stay on.
 */
NavigableDialog {
    id: pop

    property int action: -1
    property string actionName: ""
    // Opened by SettingsScreen.devKeyCapture: nothing is saved.
    property bool devOnly: false

    signal captured(int action, int modifiers, int sdlKey, int sdlScan, string label)

    // modifier toggles
    property bool _ctrl: true
    property bool _alt: true
    property bool _shift: true
    // selected key
    property bool _haveKey: false
    property int _key: 0
    property int _scan: 0
    property string _label: ""
    // key-capture state
    property bool _keyListening: false
    property string _err: ""
    property int _conflict: -1
    property string _conflictName: ""
    // Where the cursor is, for the status bar: "mods", "key" or "" (the dialog's buttons).
    property string _area: ""

    readonly property int _mods:
          (_ctrl  ? ShortcutManager.SMOD_CTRL  : 0)
        | (_alt   ? ShortcutManager.SMOD_ALT   : 0)
        | (_shift ? ShortcutManager.SMOD_SHIFT : 0)
    function _modCount() { return (_ctrl ? 1 : 0) + (_alt ? 1 : 0) + (_shift ? 1 : 0) }
    readonly property bool _canSave: _modCount() >= 2 && _haveKey && _conflict < 0

    function _isModifierKey(k) {
        return k === Qt.Key_Control || k === Qt.Key_Alt || k === Qt.Key_Shift
            || k === Qt.Key_Meta || k === Qt.Key_AltGr
            || k === Qt.Key_Super_L || k === Qt.Key_Super_R
    }
    // ⚠️ By id, never by position: the model lists rows in display order (Pause sits under
    // Quit), so keyboardModel()[id] is some other action's row.
    function _rowFor(id) {
        var rows = ShortcutManager.keyboardModel()
        for (var i = 0; i < rows.length; i++) {
            if (rows[i].action === id) return rows[i]
        }
        return null
    }
    function _recheck() {
        pop._conflict = pop._haveKey ? ShortcutManager.keyboardConflict(pop.action, pop._mods, pop._key, pop._scan) : -1
        var other = pop._conflict >= 0 ? pop._rowFor(pop._conflict) : null
        pop._conflictName = other ? other.name : ""
    }
    // Turning a modifier off is blocked when it would drop below two.
    function _toggle(which) {
        if (which === "ctrl")  { if (pop._ctrl  && pop._modCount() <= 2) return; pop._ctrl  = !pop._ctrl }
        if (which === "alt")   { if (pop._alt   && pop._modCount() <= 2) return; pop._alt   = !pop._alt }
        if (which === "shift") { if (pop._shift && pop._modCount() <= 2) return; pop._shift = !pop._shift }
        pop._recheck()
    }

    standardButtons: Dialog.Ok | Dialog.Cancel
    acceptText: qsTr("Save")
    // On Save | Cancel (_onButton) the dialog's own prompts.
    hintsOverride: _keyListening ? [
        { btn: "B", key: "Esc", act: qsTr("Stop"), kind: "stop" }
    ] : _onButton ? null : _area === "mods" ? [
        { btn: "A", key: "Enter", act: qsTr("Switch"), kind: "a" },
        { btn: "B", key: "Esc", act: qsTr("Cancel"), kind: "b" }
    ] : _area === "key" ? [
        { btn: "A", key: "Enter", act: qsTr("Set key"), kind: "a" },
        { btn: "B", key: "Esc", act: qsTr("Cancel"), kind: "b" }
    ] : null
    onHintAction: function(kind) {
        if (kind === "stop") pop._keyListening = false
        else if (kind === "b") reject()
        else if (kind === "a") {
            if (ctrlTg.activeFocus) ctrlTg.flip()
            else if (altTg.activeFocus) altTg.flip()
            else if (shiftTg.activeFocus) shiftTg.flip()
            else if (keyBtn.activeFocus && !pop._keyListening) keyBtn._start()
        }
    }

    function _toButtons() {
        var ok = pop.standardButton(Dialog.Ok)
        if (ok && ok.enabled) ok.forceActiveFocus()
        else { var c = pop.standardButton(Dialog.Cancel); if (c) c.forceActiveFocus() }
    }

    component ModToggle: Button {
        id: mt
        property string lbl: ""
        property bool on: false
        signal flip()
        activeFocusOnTab: true
        implicitWidth: Math.round(96 * Theme.uiScale)
        implicitHeight: Math.round(46 * Theme.uiScale)
        onClicked: flip()
        onActiveFocusChanged: if (activeFocus) pop._area = "mods"
        Keys.onReturnPressed: flip()
        Keys.onEnterPressed:  flip()
        Keys.onSpacePressed:  flip()
        Keys.onDownPressed: function(e) { keyBtn.forceActiveFocus(); e.accepted = true }
        Keys.onUpPressed:   function(e) { e.accepted = true }
        // 9.0.0 (25/11/2026): the app's own glass (ReliefFill) — no grey line at rest, no shadow, the neon focus.
        background: Item {
            ReliefFill {
                anchors.fill: parent
                radius: Math.round(8 * Theme.uiScale)
                hot: mt.activeFocus
                hovered: mt.hovered
                selected: mt.on
            }
        }
        contentItem: Label {
            text: mt.lbl
            color: mt.on ? Theme.inkText : Theme.text2
            font.family: Theme.family; font.pixelSize: Theme.pxBody; font.bold: mt.on
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
    }

    ColumnLayout {
        spacing: pop._px(16)

        Label {
            text: qsTr("Rebind %1").arg(pop.actionName)
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            Layout.alignment: Qt.AlignHCenter
        }
        Label {
            text: qsTr("At least two of Ctrl, Alt, Shift and one key")
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            color: Theme.text2
            Layout.alignment: Qt.AlignHCenter
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: pop._px(4)
            spacing: pop._px(12)
            ModToggle { id: ctrlTg;  lbl: "Ctrl";  on: pop._ctrl;  onFlip: pop._toggle("ctrl")
                        KeyNavigation.right: altTg }
            ModToggle { id: altTg;   lbl: "Alt";   on: pop._alt;   onFlip: pop._toggle("alt")
                        KeyNavigation.left: ctrlTg; KeyNavigation.right: shiftTg }
            ModToggle { id: shiftTg; lbl: "Shift"; on: pop._shift; onFlip: pop._toggle("shift")
                        KeyNavigation.left: altTg }
        }

        Button {
            id: keyBtn
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: pop._px(320)
            Layout.preferredHeight: pop._px(56)
            activeFocusOnTab: true
            onActiveFocusChanged: if (activeFocus) pop._area = "key"

            function _start() { pop._err = ""; pop._keyListening = true }
            onClicked: if (!pop._keyListening) _start()

            Keys.onPressed: function(event) {
                if (!pop._keyListening) {
                    var k = event.key
                    if (k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Space) { _start(); event.accepted = true }
                    else if (k === Qt.Key_Down) { pop._toButtons(); event.accepted = true }
                    else if (k === Qt.Key_Up) { ctrlTg.forceActiveFocus(); event.accepted = true }
                    return
                }
                event.accepted = true
                if (event.isAutoRepeat) return
                if (event.key === Qt.Key_Escape) { pop._keyListening = false; return }
                if (pop._isModifierKey(event.key)) return // modifiers come from the toggles

                var t = ShortcutManager.translateQtKey(event.key, event.nativeScanCode)
                if (!t.ok) { pop._err = qsTr("Not this key · a letter, number, punctuation or function key"); return }
                pop._key = t.sdlKey; pop._scan = t.sdlScan; pop._label = t.label
                pop._haveKey = true; pop._err = ""
                pop._keyListening = false
                pop._recheck()
            }

            // 9.0.0 (25/11/2026): the app's own glass (ReliefFill) — no grey line at rest, no shadow, the neon focus.
            background: Item {
                ReliefFill {
                    anchors.fill: parent
                    radius: pop._px(10)
                    hot: (pop._keyListening || keyBtn.activeFocus)
                    hovered: keyBtn.hovered
                }
            }
            contentItem: Item {
                Label {
                    visible: pop._keyListening
                    anchors.centerIn: parent
                    text: qsTr("Press the key…")
                    color: Theme.inkText; font.family: Theme.family; font.pixelSize: Theme.pxBody; font.bold: true
                }
                Label {
                    visible: !pop._keyListening
                    anchors.centerIn: parent
                    text: pop._haveKey ? pop._label : qsTr("Set a key")
                    color: pop._haveKey ? Theme.text : Theme.text3
                    font.family: Theme.family
                    font.pixelSize: pop._haveKey ? Theme.pxTitle : Theme.pxBody
                    font.bold: pop._haveKey
                }
            }
        }

        // Combined preview
        Row {
            Layout.alignment: Qt.AlignHCenter
            spacing: pop._px(7)
            Repeater {
                model: {
                    var a = []
                    if (pop._ctrl)  a.push("Ctrl")
                    if (pop._alt)   a.push("Alt")
                    if (pop._shift) a.push("Shift")
                    if (pop._haveKey) a.push(pop._label)
                    return a
                }
                delegate: Rectangle {
                    width: pvl.implicitWidth + pop._px(18); height: pop._px(30); radius: pop._px(6)
                    color: Theme.cardHigh; border.color: Theme.lineHigh; border.width: 1
                    Label {
                        id: pvl; anchors.centerIn: parent; text: modelData
                        color: Theme.text; font.family: Theme.family; font.pixelSize: Theme.pxSmall; font.bold: true
                    }
                }
            }
        }

        Label {
            text: pop._err
            visible: pop._err !== ""
            color: Theme.danger; font.family: Theme.family; font.pixelSize: Theme.pxSmall
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }
        Label {
            text: qsTr("Already used by %1").arg(pop._conflictName)
            visible: pop._conflict >= 0 && pop._conflictName.length > 0
            color: Theme.danger; font.family: Theme.family; font.pixelSize: Theme.pxSmall
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }
    }

    onAccepted: { if (_canSave && !devOnly) pop.captured(action, _mods, _key, _scan, _label) }

    function openFor(act, name) {
        action = act; actionName = name
        open()
    }

    onAboutToShow: {
        // Pre-fill from the current binding.
        var row = _rowFor(action)
        if (row) {
            _ctrl  = (row.modifiers & ShortcutManager.SMOD_CTRL)  !== 0
            _alt   = (row.modifiers & ShortcutManager.SMOD_ALT)   !== 0
            _shift = (row.modifiers & ShortcutManager.SMOD_SHIFT) !== 0
            _haveKey = true
            _key = row.key; _scan = row.scan; _label = row.label
        } else {
            _ctrl = true; _alt = true; _shift = true
            _haveKey = false; _key = 0; _scan = 0; _label = ""
        }
        _keyListening = false; _err = ""
        _recheck()
    }
    onOpened: {
        var ok = standardButton(Dialog.Ok)
        if (ok) ok.enabled = Qt.binding(function() { return pop._canSave })
        keyBtn.forceActiveFocus()
    }
    // Connections: an owner's own onClosed would replace a handler written here.
    Connections {
        target: pop
        function onClosed() { pop.devOnly = false; pop._keyListening = false; pop._area = "" }
        // Up from Save | Cancel: back to the key box.
        function onButtonsUp() { keyBtn.forceActiveFocus() }
    }
}
