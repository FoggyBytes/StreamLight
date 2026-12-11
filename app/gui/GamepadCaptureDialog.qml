import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3
import ShortcutManager 1.0

/*
 * Builds a gamepad button combo by toggling buttons in a grid. Live SDL button capture isn't
 * exposed to QML, and a picker is more reliable on a controller-only setup anyway. A valid combo
 * holds at least 3 buttons, one of them a system button (Start / Select / LB / RB:
 * ShortcutManager::gamepadMaskIsSafe), so it never collides with gameplay input.
 *
 * S35 (08/12/2026, Marcello): on the app's popup (NavigableDialog) instead of a Popup of its own
 * — title «Rebind <action>», the rule on one line (red while the combo breaks it), the grid as it
 * was, «Already used by <action>» in red, Save | Cancel. With the cursor on the grid the status
 * bar says A Select, START Save, X Clear, B Cancel; on the buttons, the dialog's own prompts.
 */
NavigableDialog {
    id: pop

    property int action: -1
    property string actionName: ""
    // Opened by SettingsScreen.devPadCapture: nothing is saved.
    property bool devOnly: false

    signal captured(int action, int mask)

    property int _mask: 0
    property var _catalog: []
    readonly property int _cols: 4

    readonly property bool _safe: ShortcutManager.gamepadMaskIsSafe(_mask)
    readonly property int  _conflict: ShortcutManager.gamepadConflict(action, _mask)
    readonly property bool _canSave: _safe && _conflict < 0
    // The action the combo already belongs to, looked up by action and never by row (§91).
    readonly property string _conflictName: {
        if (_conflict < 0) return ""
        var rows = ShortcutManager.gamepadModel()
        for (var i = 0; i < rows.length; i++)
            if (rows[i].action === _conflict) return rows[i].name
        return ""
    }
    // Whether the cursor is on the grid (each chip reports it), for the status bar.
    property int _gridFocus: 0

    function _toggle(flag) { _mask = (_mask & flag) ? (_mask & ~flag) : (_mask | flag) }

    standardButtons: Dialog.Ok | Dialog.Cancel
    acceptText: qsTr("Save")
    hintsOverride: _gridFocus > 0 ? [
        { btn: "A", key: "Enter", act: qsTr("Select"), kind: "toggle" },
        { btn: "START", key: "", act: qsTr("Save"), kind: "save" },
        { btn: "X", key: "X", act: qsTr("Clear"), kind: "clear" },
        { btn: "B", key: "Esc", act: qsTr("Cancel"), kind: "b" }
    ] : null
    onHintAction: function(kind) {
        if (kind === "toggle") {
            for (var i = 0; i < rep.count; i++)
                if (rep.itemAt(i).activeFocus) { _toggle(_catalog[i].flag); break }
        }
        else if (kind === "save") _commit()
        else if (kind === "clear") _mask = 0
        else if (kind === "b") reject()
    }

    function _commit() {
        if (!_canSave) return
        if (!devOnly) pop.captured(action, _mask)
        close()
    }
    onAccepted: { if (_canSave && !devOnly) pop.captured(action, _mask) }

    function openFor(act, name, mask) {
        action = act; actionName = name; _mask = mask
        _catalog = ShortcutManager.gamepadButtonCatalog()
        open()
    }

    onOpened: {
        var ok = standardButton(Dialog.Ok)
        if (ok) ok.enabled = Qt.binding(function() { return pop._canSave })
        if (rep.count > 0) rep.itemAt(0).forceActiveFocus()
    }
    // Connections: an owner's own onClosed would replace a handler written here.
    Connections {
        target: pop
        function onClosed() { pop.devOnly = false }
        // Up from Save | Cancel: back to the grid's last row.
        function onButtonsUp() { if (rep.count > 0) rep.itemAt(Math.max(0, rep.count - pop._cols)).forceActiveFocus() }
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
            text: qsTr("At least 3 buttons, one of Start, Select, LB, RB")
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            color: pop._mask !== 0 && !pop._safe ? Theme.danger : Theme.text2
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }

        GridLayout {
            id: grid
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: pop._px(4)
            columns: pop._cols
            rowSpacing: pop._px(10)
            columnSpacing: pop._px(10)

            Repeater {
                id: rep
                model: pop._catalog
                delegate: Button {
                    id: chip
                    Layout.preferredWidth: pop._px(84)
                    Layout.preferredHeight: pop._px(64)
                    activeFocusOnTab: true
                    readonly property bool _sel: (pop._mask & modelData.flag) !== 0
                    onActiveFocusChanged: pop._gridFocus += activeFocus ? 1 : -1

                    onClicked: pop._toggle(modelData.flag)
                    Keys.onPressed: function(event) {
                        var k = event.key
                        if (k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Space) {
                            pop._toggle(modelData.flag); event.accepted = true
                        }
                        // START (F18 from the pad) saves; X (Menu from the pad), X and Delete clear.
                        else if (k === Qt.Key_F18) { pop._commit(); event.accepted = true }
                        else if (k === Qt.Key_Menu || k === Qt.Key_X || k === Qt.Key_Delete) {
                            pop._mask = 0; event.accepted = true
                        }
                        else if (k === Qt.Key_Down) {
                            var nd = index + pop._cols
                            if (nd < rep.count) rep.itemAt(nd).forceActiveFocus()
                            else { var ok = pop.standardButton(Dialog.Ok); if (ok && ok.enabled) ok.forceActiveFocus()
                                   else { var c = pop.standardButton(Dialog.Cancel); if (c) c.forceActiveFocus() } }
                            event.accepted = true
                        }
                        else if (k === Qt.Key_Up) {
                            if (index - pop._cols >= 0) rep.itemAt(index - pop._cols).forceActiveFocus()
                            event.accepted = true
                        }
                        else if (k === Qt.Key_Left) {
                            if (index % pop._cols > 0) rep.itemAt(index - 1).forceActiveFocus()
                            event.accepted = true
                        }
                        else if (k === Qt.Key_Right) {
                            if (index % pop._cols < pop._cols - 1 && index + 1 < rep.count) rep.itemAt(index + 1).forceActiveFocus()
                            event.accepted = true
                        }
                    }

                    // 9.0.0 (25/11/2026): the app's own glass (ReliefFill) — no grey line at rest, no shadow, the neon focus.
                    background: Item {
                        ReliefFill {
                            anchors.fill: parent
                            radius: pop._px(8)
                            hot: chip.activeFocus
                            hovered: chip.hovered
                            selected: chip._sel
                        }
                    }
                    contentItem: Item {
                        // The glyph (and its caption) centred, so caption-less face buttons are too.
                        Column {
                            anchors.centerIn: parent
                            spacing: pop._px(3)
                            PadGlyph {
                                anchors.horizontalCenter: parent.horizontalCenter
                                buttonKey: modelData.key
                                label: modelData.label
                                size: pop._px(22)
                            }
                            Label {
                                // Face buttons (A/B/X/Y) carry their symbol in the glyph itself and
                                // differ per vendor, so a fixed Xbox-named caption would mislabel
                                // PS/Switch icons.
                                visible: !["A","B","X","Y"].includes(modelData.key)
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.label
                                color: chip._sel ? Theme.inkText : Theme.text2
                                font.family: Theme.family; font.pixelSize: Theme.pxCaption
                            }
                        }
                    }
                }
            }
        }

        Label {
            text: qsTr("Already used by %1").arg(pop._conflictName)
            visible: pop._conflict >= 0 && pop._conflictName.length > 0
            color: Theme.danger
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }
    }
}
