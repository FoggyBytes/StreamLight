import Theme 1.0
import SystemProperties 1.0
import InputHints 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

/*
 * A resolution outside the strip — opened by the «Custom» pill of Settings, the game's page and
 * the host's profiles. Twin of CustomFrameRateDialog: same popup, same rules.
 *
 * S28 (04/12/2026, variant E of docs/mockups/serie/personalizza, Marcello): on the app's popup
 * (NavigableDialog) where it was a Popup built by hand. Two ways, chosen when it opens:
 *   • from the PAD the number keypad is part of the popup (NumberPad) in place of the buttons:
 *     A types, X deletes, LB/RB move between width and height, the last key (Start) is «Next» on
 *     the width and «Apply» on the height, B cancels;
 *   • with mouse and keyboard the fields and Apply | Cancel; Enter applies, Tab and the arrows
 *     move between the fields.
 * The line under the fields says what this machine's display is, or — in red with a ✕ — what is
 * wrong with the numbers; Apply does nothing while they are wrong. Encoders want even sizes:
 * the numbers are rounded down on the way out.
 *
 * ⚠️ The signal is `resolutionChosen`, not `accepted(w, h)` as before: Dialog has its own accepted().
 */
NavigableDialog {
    id: dlg

    signal resolutionChosen(int outWidth, int outHeight)

    property int initWidth:  1920
    property int initHeight: 1080

    readonly property int _minDim: 256
    readonly property int _maxDim: 7680

    // Fixed when it opens: the pad's way or the mouse and keyboard's (InputHints.padActive).
    property bool padMode: false
    // The development hook opens it in the pad's way whatever the last input was.
    property var _forcePad: undefined     // true / false from the development hook, else undefined
    // The field the keypad types into (pad's way): 0 width, 1 height.
    property int _field: 0
    readonly property Item _target: _field === 0 ? wField : hField

    property string _nativeHint: ""

    function _parse(field) { var n = parseInt(field.text, 10); return isNaN(n) ? 0 : n }
    readonly property int  _w: _parse(wField)
    readonly property int  _h: _parse(hField)
    readonly property bool _wOk: _w >= _minDim && _w <= _maxDim
    readonly property bool _hOk: _h >= _minDim && _h <= _maxDim
    readonly property bool _valid: _wOk && _hOk

    standardButtons: padMode ? Dialog.NoButton : (Dialog.Ok | Dialog.Cancel)
    acceptText: qsTr("Apply")
    // Mouse and keyboard: Enter on a field applies, and the bar says so.
    fieldHint: padMode ? "" : qsTr("Apply")
    onFieldActivated: _apply()
    hintsOverride: padMode ? [
        { btn: "A", key: "Enter", act: qsTr("Type"), kind: "type" },
        { btn: "X", key: "X", act: qsTr("Delete"), kind: "bksp" },
        { btn: "LB", key: "", act: "", kind: "field" },
        { btn: "RB", key: "", act: qsTr("Width · Height"), kind: "field" },
        { btn: "START", key: "", act: _field === 0 ? qsTr("Next") : qsTr("Apply"), kind: "done" },
        { btn: "B", key: "Esc", act: qsTr("Cancel"), kind: "b" }
    ] : null
    onHintAction: function(kind) {
        if (kind === "type") keypad.press(keypad.cur)
        else if (kind === "bksp") keypad.act("bksp")
        else if (kind === "field") _pick(_field === 0 ? 1 : 0)
        else if (kind === "done") _done()
        else if (kind === "b") reject()
    }

    function _pick(f) {
        _field = f
        var t = _target
        t.persistentSelection = true
        t.selectAll()
    }
    // Start / the last key: on the width it goes on to the height, on the height it applies.
    function _done() {
        if (padMode && _field === 0) { _pick(1); return }
        _apply()
    }
    function _apply() {
        if (!_valid) return
        if (devOnly) { close(); return }
        // Encoders require even dimensions — round down to the nearest even value.
        resolutionChosen(_w - (_w % 2), _h - (_h % 2))
        close()
    }
    onAccepted: { if (_valid && !devOnly) resolutionChosen(_w - (_w % 2), _h - (_h % 2)) }

    onAboutToShow: {
        padMode = _forcePad !== undefined ? _forcePad : InputHints.padActive
        _forcePad = undefined
        var v = SystemProperties.videoOptions()
        var hint = v.resHint ? v.resHint : ""
        _nativeHint = hint.length === 0 ? ""
            : (v.displays > 1 ? qsTr("Your displays are %1").arg(hint)
                              : qsTr("This display is %1").arg(hint))
        wField.text = String(initWidth)
        hField.text = String(initHeight)
        keypad.reset()
    }
    onOpened: {
        var ok = standardButton(Dialog.Ok)
        if (ok) ok.enabled = Qt.binding(function() { return dlg._valid })
        if (padMode) { _pick(0); keyScope.forceActiveFocus() }
        else { wField.forceActiveFocus(); wField.selectAll() }
    }
    // Connections: an owner's own onClosed would replace a handler written here.
    Connections {
        target: dlg
        function onClosed() { wField.persistentSelection = false; hField.persistentSelection = false; dlg.devOnly = false }
    }

    component DimField: TextField {
        id: df
        property bool active: false
        // Red on the wrong number only, not on both.
        property bool ok: true
        Layout.preferredWidth: Math.round(130 * Theme.k)
        implicitHeight: Math.round(48 * Theme.k)
        color: df.ok ? Theme.text : Theme.danger
        selectionColor: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
        selectedTextColor: color
        font.family: Theme.family
        font.pixelSize: Theme.pxTitle
        font.bold: true
        horizontalAlignment: TextInput.AlignHCenter
        inputMethodHints: Qt.ImhDigitsOnly
        validator: IntValidator { bottom: 0; top: 99999 }
        // The pad's way types with the keypad: a click only chooses the field, the focus stays put.
        readOnly: dlg.padMode
        activeFocusOnPress: !dlg.padMode
        background: ReliefFill {
            radius: Math.round(8 * Theme.k)
            hot: df.activeFocus || df.active || !df.ok
            hue: !df.ok ? Theme.danger : Theme.accentFill
        }
        // The cursor, drawn here in the pad's way: the focus is on the keypad, and Material shows
        // its own only with the focus on the field. Hidden over a selection.
        Rectangle {
            visible: df.active && df.selectionStart === df.selectionEnd
            x: Math.round(df.cursorRectangle.x)
            y: Math.round(df.cursorRectangle.y)
            width: 2
            height: df.cursorRectangle.height
            color: Theme.ink
        }
    }

    // In the pad's way the focus is here and every key goes to the keypad first. An Item, not a
    // FocusScope: a scope would hand its focus on to the field a click had chosen.
    Item {
        id: keyScope
        implicitWidth: col.implicitWidth
        implicitHeight: col.implicitHeight
        Keys.onPressed: function(event) {
            if (!dlg.padMode) return
            var k = event.key
            if (k === Qt.Key_Escape) { dlg.reject(); event.accepted = true; return }
            if (k === Qt.Key_F16 || k === Qt.Key_F17) { dlg._pick(dlg._field === 0 ? 1 : 0); event.accepted = true; return }
            event.accepted = keypad.handleKey(event)
        }

        ColumnLayout {
            id: col
            anchors.fill: parent
            spacing: dlg._px(16)

            Label {
                text: qsTr("Custom resolution")
                font.family: Theme.family
                font.pixelSize: Theme.pxH2
                font.weight: Font.DemiBold
                color: Theme.text
                Layout.alignment: Qt.AlignHCenter
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: dlg._px(12)
                DimField {
                    id: wField
                    ok: dlg._wOk
                    active: dlg.padMode && dlg._field === 0
                    onPressed: if (dlg.padMode) { dlg._pick(0); keyScope.forceActiveFocus() }
                    Keys.onReturnPressed: dlg._apply()
                    Keys.onEnterPressed:  dlg._apply()
                    Keys.onRightPressed: function(event) {
                        if (cursorPosition === length) hField.forceActiveFocus(); else event.accepted = false
                    }
                    Keys.onDownPressed: dlg.standardButton(Dialog.Ok).forceActiveFocus()
                }
                Label {
                    text: "×"
                    color: Theme.text3
                    font.family: Theme.family
                    font.pixelSize: Theme.pxH2
                    Layout.alignment: Qt.AlignVCenter
                }
                DimField {
                    id: hField
                    ok: dlg._hOk
                    active: dlg.padMode && dlg._field === 1
                    onPressed: if (dlg.padMode) { dlg._pick(1); keyScope.forceActiveFocus() }
                    Keys.onReturnPressed: dlg._apply()
                    Keys.onEnterPressed:  dlg._apply()
                    Keys.onLeftPressed: function(event) {
                        if (cursorPosition === 0) wField.forceActiveFocus(); else event.accepted = false
                    }
                    Keys.onDownPressed: dlg.standardButton(Dialog.Ok).forceActiveFocus()
                }
            }

            // What this display is while the numbers are sane; what is wrong with them when not.
            Row {
                Layout.alignment: Qt.AlignHCenter
                spacing: dlg._px(8)
                visible: !dlg._valid || dlg._nativeHint.length > 0
                Label {
                    visible: !dlg._valid
                    text: "✕"
                    color: Theme.danger
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                }
                Label {
                    text: dlg._valid ? dlg._nativeHint
                                     : qsTr("Between %1 and %2 px").arg(dlg._minDim).arg(dlg._maxDim)
                    color: dlg._valid ? Theme.text2 : Theme.danger
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                }
            }

            NumberPad {
                id: keypad
                visible: dlg.padMode
                target: dlg._target
                doneLabel: dlg._field === 0 ? qsTr("Next") : qsTr("Apply")
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: dlg._px(4)
                onDone: dlg._done()
            }
        }
    }
    onButtonsUp: wField.forceActiveFocus()

    // Development (docs/strumenti): open it in the pad's way or the mouse's, whatever the last input was.
    // Marked devOnly: applying it writes nothing.
    property bool devOnly: false
    function devOpen(pad) { devOnly = true; _forcePad = pad; open() }
}
