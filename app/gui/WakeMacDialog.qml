import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3
import InputHints 1.0

/*
 * Wake-on-LAN: a second MAC for the magic packet (8.1.0, issue #45). Option A of the mockup,
 * chosen by Marcello on 28/10/2026: a tile in the host's Options opens this.
 *
 * The host reports the MAC of the card it answers on — the one it streams on — and on a PC with
 * two cards that may not be the one that wakes it. The MAC typed here is sent IN ADDITION,
 * never instead (NvComputer::wakeMacAddress): a wrong one cannot break a wake that already works.
 *
 * Built like the rename dialog in HomeScreen, in a file of its own because HomeScreen imports
 * Controls 2.2, which has neither placeholderTextColor nor Dialog.standardButton(). The pad types
 * with the hex keys of the on-screen keyboard; separators are optional.
 *
 * The owner sets `model` (the ComputerModel) and `pcIndex` before open(), and handles onClosed
 * for the focus: a handler there replaces one here, so this file keeps none.
 */
NavigableDialog {
    id: dlg

    property var model: null
    property int pcIndex: -1
    property string pcName: ""
    property string _reported: ""

    standardButtons: Dialog.Ok | Dialog.Cancel
    acceptText: qsTr("Save")
    // S10 (02/12/2026): the status bar, the field's A, and the dialog standing above the keyboard
    // from the start, as Rename (S9). The owner sets appShell.
    fieldHint: InputHints.padActive ? qsTr("Edit") : qsTr("Save")
    onFieldActivated: { if (InputHints.padActive) macKeyboard.open(); else if (dlg._valid) dlg.accept() }
    keyboard: macKeyboard

    // Same rule as ComputerModel::setHostWakeMac, so OK is never offered for a value it would
    // refuse: empty (= remove), or twelve hex digits, not all zero, not a group address.
    readonly property string _digits: macField.text.replace(/[:\-. ]/g, "")
    readonly property bool _valid: _digits.length === 0
                                   || (/^[0-9A-Fa-f]{12}$/.test(_digits)
                                       && !/^0{12}$/.test(_digits)
                                       && (parseInt(_digits.substring(0, 2), 16) & 1) === 0)

    onAboutToShow: {
        var macs = model && pcIndex >= 0 ? model.hostWakeMacs(pcIndex) : ({})
        _reported = macs.reported || ""
        macField.text = macs.extra || ""
    }
    onOpened: {
        var ok = standardButton(Dialog.Ok)
        if (ok) ok.enabled = Qt.binding(function() { return dlg._valid })
        macField.forceActiveFocus()
        macField.selectAll()
    }
    onAccepted: {
        if (model && pcIndex >= 0 && _valid) model.setHostWakeMac(pcIndex, macField.text)
    }

    ColumnLayout {
        spacing: dlg._px(18)

        // S10 (Marcello, 02/12/2026): the title says it all; the MAC the host reports in small above
        // the field.
        Label {
            textFormat: Text.PlainText
            text: qsTr("Wake %1 also with").arg(dlg.pcName)
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            elide: Text.ElideRight
            Layout.maximumWidth: dlg._px(520)
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: dlg._reported.length ? qsTr("Reported: %1").arg(dlg._reported)
                                       : qsTr("No MAC address reported")
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            color: Theme.text2
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: -dlg._px(10)
        }

        TextField {
            id: macField
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: dlg._px(360)
            implicitHeight: dlg._px(48)
            maximumLength: 17
            // No placeholder: Material floats it up to the border as the field takes the focus,
            // which here is at once (28/10). The example lives in the line under the field.
            color: Theme.text
            selectionColor: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
            selectedTextColor: Theme.text
            font.family: Theme.monoFamily
            font.pixelSize: Theme.pxTitle
            font.bold: true
            horizontalAlignment: TextInput.AlignHCenter
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhUppercaseOnly
            focus: true

            // 9.0.0 (25/11/2026): the app's own glass (ReliefFill) — no grey line at rest, no shadow, the neon focus.
            background: ReliefFill {
                radius: dlg._px(8)
                hot: macField.activeFocus || !dlg._valid
                hue: !dlg._valid ? Theme.danger : Theme.accentFill
            }

            // The pad's A opens the on-screen keyboard; Enter on a keyboard saves.
            Keys.onReturnPressed: function(event) { if (!macKeyboard.offer(event) && dlg._valid) dlg.accept() }
            Keys.onEnterPressed:  function(event) { if (!macKeyboard.offer(event) && dlg._valid) dlg.accept() }
            Keys.onSpacePressed:  function(event) { event.accepted = macKeyboard.offer(event) }
        }

        Label {
            text: dlg._valid ? qsTr("Another network card of this PC. Empty = none.")
                             : qsTr("Twelve hex digits, like D8:BB:C1:52:0E:9F")
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            color: dlg._valid ? Theme.text2 : Theme.danger
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: dlg._px(520)
        }
    }

    // Hex keys: digits and A-F are all a MAC needs.
    VirtualKeyboard {
        id: macKeyboard
        target: macField
        mode: "hex"
        appShell: dlg.appShell
        liftDialog: dlg
        onAccepted: { if (dlg._valid) { close(); dlg.accept() } }
    }
}
