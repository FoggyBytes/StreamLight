import Theme 1.0
import SystemProperties 1.0
import InputHints 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

/*
 * A frame rate outside the strip (5.5.0) — opened by the «Custom» pill of Settings, the game's
 * page and the host's profiles. Twin of CustomResolutionDialog: same popup, same rules, one
 * number instead of two.
 *
 * It exists because the frame-rate strip is a closed list, and until 5.4.0 nobody noticed:
 * StreamLight read Moonlight's settings store, so a rate Moonlight offered — the client display's
 * own — arrived already chosen. With our own store a 165 Hz panel had no way to ask for 165
 * (issue #13). The display's own rates are in the strip next door, so this is for everything
 * else: a deliberate cap, or a rate no display reports.
 *
 * S28 (04/12/2026, variant E of docs/mockups/serie/personalizza): on the app's popup. From the PAD
 * the number keypad is part of it in place of the buttons (A types, X deletes, the last key and
 * Start apply, B cancels); with mouse and keyboard the field and Apply | Cancel, Enter applies.
 *
 * ⚠️ The signal is `frameRateChosen`, not `accepted(fps)` as before: Dialog has its own accepted().
 */
NavigableDialog {
    id: dlg

    signal frameRateChosen(int outFps)

    property int initFps: 60

    /*
     * ⚠️ Our own bounds, not the protocol's: nothing in moonlight-common-c rejects a frame
     * rate. Below 24 the stream stops being watchable and above 480 there is no hardware,
     * so these are the edges of "the user meant this" rather than of what would work.
     */
    readonly property int _minFps: 24
    readonly property int _maxFps: 480

    property bool padMode: false
    property var _forcePad: undefined     // true / false from the development hook, else undefined
    property string _nativeHint: ""

    readonly property int  _fps: { var n = parseInt(fpsField.text, 10); return isNaN(n) ? 0 : n }
    readonly property bool _valid: _fps >= _minFps && _fps <= _maxFps

    standardButtons: padMode ? Dialog.NoButton : (Dialog.Ok | Dialog.Cancel)
    acceptText: qsTr("Apply")
    // Mouse and keyboard: Enter on a field applies, and the bar says so.
    fieldHint: padMode ? "" : qsTr("Apply")
    onFieldActivated: _apply()
    hintsOverride: padMode ? [
        { btn: "A", key: "Enter", act: qsTr("Type"), kind: "type" },
        { btn: "X", key: "X", act: qsTr("Delete"), kind: "bksp" },
        { btn: "START", key: "", act: qsTr("Apply"), kind: "done" },
        { btn: "B", key: "Esc", act: qsTr("Cancel"), kind: "b" }
    ] : null
    onHintAction: function(kind) {
        if (kind === "type") keypad.press(keypad.cur)
        else if (kind === "bksp") keypad.act("bksp")
        else if (kind === "done") _apply()
        else if (kind === "b") reject()
    }

    function _apply() {
        if (!_valid) return
        if (devOnly) { close(); return }
        frameRateChosen(_fps)
        close()
    }
    onAccepted: { if (_valid && !devOnly) frameRateChosen(_fps) }

    onAboutToShow: {
        padMode = _forcePad !== undefined ? _forcePad : InputHints.padActive
        _forcePad = undefined
        var v = SystemProperties.videoOptions()
        var hint = v.fpsHint ? v.fpsHint : ""
        _nativeHint = hint.length === 0 ? ""
            : (v.displays > 1 ? qsTr("Your displays run at %1").arg(hint)
                              : qsTr("This display runs at %1").arg(hint))
        fpsField.text = String(initFps)
        keypad.reset()
    }
    onOpened: {
        var ok = standardButton(Dialog.Ok)
        if (ok) ok.enabled = Qt.binding(function() { return dlg._valid })
        fpsField.persistentSelection = padMode
        fpsField.selectAll()
        if (padMode) keyScope.forceActiveFocus()
        else fpsField.forceActiveFocus()
    }
    // Connections: an owner's own onClosed would replace a handler written here.
    Connections {
        target: dlg
        function onClosed() { fpsField.persistentSelection = false; dlg.devOnly = false }
    }

    // In the pad's way the focus is here and every key goes to the keypad first (an Item, not a
    // FocusScope: a scope would hand its focus on to the field).
    Item {
        id: keyScope
        implicitWidth: col.implicitWidth
        implicitHeight: col.implicitHeight
        Keys.onPressed: function(event) {
            if (!dlg.padMode) return
            if (event.key === Qt.Key_Escape) { dlg.reject(); event.accepted = true; return }
            event.accepted = keypad.handleKey(event)
        }

        ColumnLayout {
            id: col
            anchors.fill: parent
            spacing: dlg._px(16)

            Label {
                text: qsTr("Custom frame rate")
                font.family: Theme.family
                font.pixelSize: Theme.pxH2
                font.weight: Font.DemiBold
                color: Theme.text
                Layout.alignment: Qt.AlignHCenter
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: dlg._px(12)
                TextField {
                    id: fpsField
                    Layout.preferredWidth: Math.round(130 * Theme.k)
                    implicitHeight: Math.round(48 * Theme.k)
                    color: dlg._valid ? Theme.text : Theme.danger
                    selectionColor: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
                    selectedTextColor: color
                    font.family: Theme.family
                    font.pixelSize: Theme.pxTitle
                    font.bold: true
                    horizontalAlignment: TextInput.AlignHCenter
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: IntValidator { bottom: 0; top: 9999 }
                    // The pad's way types with the keypad: the focus stays on it.
                    readOnly: dlg.padMode
                    activeFocusOnPress: !dlg.padMode
                    background: ReliefFill {
                        radius: Math.round(8 * Theme.k)
                        hot: fpsField.activeFocus || dlg.padMode || !dlg._valid
                        hue: !dlg._valid ? Theme.danger : Theme.accentFill
                    }
                    // The cursor in the pad's way (Material draws its own only with the focus on
                    // the field). Hidden over a selection.
                    Rectangle {
                        visible: dlg.padMode && fpsField.selectionStart === fpsField.selectionEnd
                        x: Math.round(fpsField.cursorRectangle.x)
                        y: Math.round(fpsField.cursorRectangle.y)
                        width: 2
                        height: fpsField.cursorRectangle.height
                        color: Theme.ink
                    }
                    Keys.onReturnPressed: dlg._apply()
                    Keys.onEnterPressed:  dlg._apply()
                    Keys.onDownPressed: dlg.standardButton(Dialog.Ok).forceActiveFocus()
                }
                Label {
                    text: qsTr("fps")
                    color: Theme.text3
                    font.family: Theme.family
                    font.pixelSize: Theme.pxBody
                    Layout.alignment: Qt.AlignVCenter
                }
            }

            // What this display runs at while the number is sane; what is wrong with it when not.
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
                                     : qsTr("Between %1 and %2 fps").arg(dlg._minFps).arg(dlg._maxFps)
                    color: dlg._valid ? Theme.text2 : Theme.danger
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                }
            }

            NumberPad {
                id: keypad
                visible: dlg.padMode
                target: fpsField
                doneLabel: qsTr("Apply")
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: dlg._px(4)
                onDone: dlg._apply()
            }
        }
    }
    onButtonsUp: fpsField.forceActiveFocus()

    // Development (docs/strumenti): open it in the pad's way or the mouse's, whatever the last input was.
    // Marked devOnly: applying it writes nothing.
    property bool devOnly: false
    function devOpen(pad) { devOnly = true; _forcePad = pad; open() }
}
