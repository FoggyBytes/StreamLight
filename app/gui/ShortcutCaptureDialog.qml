import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3
import ShortcutManager 1.0

// Rebind a keyboard shortcut as toggleable modifiers + a single key. Modifiers
// are toggles (Ctrl/Alt/Shift, at least two required) rather than physically
// held, and the key is captured on its own — so there's no live-combo modifier
// race and Shift never mutates digits/punctuation. The key binds by hardware
// scan code, so it works on any keyboard layout.
Popup {
    id: pop

    // 7.0.0: the shared spring in and quick out (PopEnter/PopExit), off with Reduce animations.
    enter: PopEnter {}
    exit: PopExit {}

    property int action: -1
    property string actionName: ""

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

    modal: true
    Overlay.modal: Item {}
    focus: true
    // Placed in the window, not in whatever opened it (7.0.0): x and y are worked out on the
    // overlay, and a popup positions itself in its PARENT's coordinates — opened from inside
    // a dialog, it landed off to the right by the dialog's own offset.
    parent: Overlay.overlay
    x: (Overlay.overlay ? (Overlay.overlay.width  - width)  / 2 : 0)
    y: (Overlay.overlay ? Math.max(40, Overlay.overlay.height * 0.12) : 40)
    closePolicy: Popup.CloseOnEscape

    // The window scale every other dialog is drawn at (6.3.1): this one opens over Settings,
    // which scales, and was itself in fixed pixels. Hairlines stay 1 px. ModToggle below is an
    // inline component and cannot see this id, so it multiplies by Theme.uiScale itself.
    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }

    padding: _px(32)

    background: Rectangle {
        color: Theme.card; border.color: Theme.lineHigh; border.width: 1; radius: pop._px(12)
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
        Keys.onReturnPressed: flip()
        Keys.onEnterPressed:  flip()
        Keys.onSpacePressed:  flip()
        background: Rectangle {
            radius: Math.round(8 * Theme.uiScale)
            // Glass (05/11/2026, variant A of docs/mockups/pulsanti).
            color: mt.activeFocus ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.22)
                 : mt.on          ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.18)
                 :                  Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
            border.color: mt.activeFocus ? Theme.accentFill
                        : mt.on ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.55)
                        : Theme.lineHigh
            border.width: mt.activeFocus ? 2 : 1
        }
        contentItem: Label {
            text: mt.lbl
            color: mt.on ? Theme.inkText : Theme.text2
            font.family: Theme.family; font.pixelSize: Math.round(Theme.fontBody * Theme.uiScale); font.bold: mt.on
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
    }

    contentItem: ColumnLayout {
        spacing: pop._px(16)

        Label {
            text: qsTr("REBIND SHORTCUT")
            font.family: Theme.family; font.pixelSize: pop._px(Theme.fontSmall); font.bold: true
            font.letterSpacing: 1.6 * pop._u; color: Theme.text3
            Layout.alignment: Qt.AlignHCenter
        }
        Label {
            text: pop.actionName
            font.family: Theme.family; font.pixelSize: pop._px(Theme.fontTitle); color: Theme.text
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: pop._px(520)
        }

        Label {
            text: qsTr("MODIFIERS")
            font.family: Theme.family; font.pixelSize: pop._px(Theme.fontCaption); font.bold: true
            font.letterSpacing: 1.4 * pop._u; color: Theme.text3
            Layout.alignment: Qt.AlignHCenter
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: pop._px(12)
            // Arrows between the three and down to the key: the pad sends arrows in a popup,
            // and these had none, so it could not reach them at all.
            ModToggle {
                id: ctrlTg;  lbl: "Ctrl";  on: pop._ctrl;  onFlip: pop._toggle("ctrl")
                Keys.onRightPressed: altTg.forceActiveFocus()
                Keys.onDownPressed: keyBtn.forceActiveFocus()
            }
            ModToggle {
                id: altTg;   lbl: "Alt";   on: pop._alt;   onFlip: pop._toggle("alt")
                Keys.onLeftPressed: ctrlTg.forceActiveFocus()
                Keys.onRightPressed: shiftTg.forceActiveFocus()
                Keys.onDownPressed: keyBtn.forceActiveFocus()
            }
            ModToggle {
                id: shiftTg; lbl: "Shift"; on: pop._shift; onFlip: pop._toggle("shift")
                Keys.onLeftPressed: altTg.forceActiveFocus()
                Keys.onDownPressed: keyBtn.forceActiveFocus()
            }
        }

        Label {
            text: qsTr("KEY")
            font.family: Theme.family; font.pixelSize: pop._px(Theme.fontCaption); font.bold: true
            font.letterSpacing: 1.4 * pop._u; color: Theme.text3
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: pop._px(2)
        }
        Button {
            id: keyBtn
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: pop._px(320)
            Layout.preferredHeight: pop._px(56)
            activeFocusOnTab: true
            focus: true

            function _start() { pop._err = ""; pop._keyListening = true }
            onClicked: if (!pop._keyListening) _start()
            Keys.onReturnPressed: if (!pop._keyListening) _start()
            Keys.onEnterPressed:  if (!pop._keyListening) _start()
            Keys.onSpacePressed:  if (!pop._keyListening) _start()

            Keys.onPressed: function(event) {
                if (!pop._keyListening) {
                    // Save is disabled until the combo is valid, and a disabled button cannot
                    // take the focus.
                    if (event.key === Qt.Key_Down) { (saveBtn.enabled ? saveBtn : cancelBtn).forceActiveFocus(); event.accepted = true }
                    else if (event.key === Qt.Key_Up) { altTg.forceActiveFocus(); event.accepted = true }
                    return
                }
                event.accepted = true
                if (event.isAutoRepeat) return
                if (event.key === Qt.Key_Escape) { pop._keyListening = false; return }
                if (pop._isModifierKey(event.key)) return // modifiers come from the toggles

                var t = ShortcutManager.translateQtKey(event.key, event.nativeScanCode)
                if (!t.ok) { pop._err = qsTr("Unsupported key — try a letter, number, punctuation or function key."); return }
                pop._key = t.sdlKey; pop._scan = t.sdlScan; pop._label = t.label
                pop._haveKey = true; pop._err = ""
                pop._keyListening = false
                pop._recheck()
            }

            background: Rectangle {
                radius: pop._px(10)
                // Glass (05/11/2026): listening or focused = the wash tinted by the accent.
                color: (pop._keyListening || keyBtn.activeFocus)
                       ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.22)
                       : Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
                border.color: (pop._keyListening || keyBtn.activeFocus) ? Theme.accentFill : Theme.lineHigh
                border.width: (pop._keyListening || keyBtn.activeFocus) ? 2 : 1
            }
            contentItem: Item {
                Label {
                    visible: pop._keyListening
                    anchors.centerIn: parent
                    text: qsTr("Press the key…")
                    color: Theme.inkText; font.family: Theme.family; font.pixelSize: pop._px(Theme.fontBody); font.bold: true
                }
                Label {
                    visible: !pop._keyListening
                    anchors.centerIn: parent
                    text: pop._haveKey ? pop._label : qsTr("Press a key to set")
                    color: pop._haveKey ? Theme.text : Theme.text3
                    font.family: Theme.family
                    font.pixelSize: pop._px(pop._haveKey ? Theme.fontTitle : Theme.fontBody)
                    font.bold: pop._haveKey
                }
            }
        }

        // Combined preview
        Row {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: pop._px(2)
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
                        color: Theme.text; font.family: Theme.family; font.pixelSize: pop._px(Theme.fontSmall); font.bold: true
                    }
                }
            }
        }

        Label {
            text: pop._err
            visible: pop._err !== ""
            color: Theme.danger; font.family: Theme.family; font.pixelSize: pop._px(Theme.fontSmall)
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: pop._px(380)
        }
        Label {
            text: qsTr("Keep at least two modifiers.")
            visible: pop._modCount() < 2
            color: Theme.warning; font.family: Theme.family; font.pixelSize: pop._px(Theme.fontSmall)
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }
        Label {
            text: qsTr("Already used by “%1” — pick a different combination.").arg(pop._conflictName)
            visible: pop._conflict >= 0
            color: Theme.warning; font.family: Theme.family; font.pixelSize: pop._px(Theme.fontSmall)
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: pop._px(380)
        }

        // The app's own dialog buttons, where these were hand-drawn copies of them: Save now
        // greys out the same way every other disabled button does.
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: pop._px(4)
            spacing: pop._px(14)
            DialogButton {
                id: saveBtn
                text: qsTr("Save")
                affirmative: true
                enabled: pop._canSave
                onActivated: pop._commit()
                Keys.onRightPressed: cancelBtn.forceActiveFocus()
                Keys.onUpPressed: keyBtn.forceActiveFocus()
            }
            DialogButton {
                id: cancelBtn
                text: qsTr("Cancel")
                onActivated: pop.close()
                Keys.onLeftPressed: if (saveBtn.enabled) saveBtn.forceActiveFocus()
                Keys.onUpPressed: keyBtn.forceActiveFocus()
            }
        }
    }

    function _commit() {
        if (!_canSave) return
        pop.captured(action, _mods, _key, _scan, _label)
        pop.close()
    }

    onOpened: {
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
        keyBtn.forceActiveFocus()
    }
}
