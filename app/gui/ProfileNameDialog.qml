import Theme 1.0
import InputHints 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

/*
 * Renaming a host profile — opened by Rename in the X menu of the profiles page (a new profile
 * is not asked for a name).
 *
 * S31 (04/12/2026, variant B «Come Rename» of docs/mockups/serie/nome-profilo, Marcello): built as
 * the host's Rename (renamePcDialog in HomeScreen, S9) on the app's popup, where it was a Popup
 * built by hand. Title «Rename Docked», the name in a field already selected, the limit in small
 * under it, Rename | Cancel. The pad's A on the field opens the on-screen keyboard (its keys in the
 * status bar, the popup standing above it); Enter on a keyboard renames.
 *
 * ⚠️ The eight ready-made names (6.0.0: «Docked», «TV», «Handheld»…) are gone: they were there
 * because a pad could not type, and since 8.0.0 it can.
 * ⚠️ The signal is `nameChosen`, not `accepted(name)` as before: Dialog has its own accepted().
 * ⚠️ B: before S31 the pad's B closed this popup AND left the page under it; the app's popup takes
 * the status bar and B with it.
 */
NavigableDialog {
    id: dlg

    signal nameChosen(string outName)

    property string initName: ""
    property int    maxLength: 20

    readonly property bool _valid: nameField.text.trim().length > 0

    standardButtons: Dialog.Ok | Dialog.Cancel
    acceptText: qsTr("Rename")
    // A name half typed (G1 D6.1): only B closes it, not a click outside.
    holdOnOutsideClick: true
    // A on the field: with the pad it opens the on-screen keyboard; on a keyboard Enter renames.
    fieldHint: InputHints.padActive ? qsTr("Edit") : qsTr("Rename")
    keyboard: nameKeyboard
    onFieldActivated: { if (InputHints.padActive) nameKeyboard.open(); else dlg._rename() }

    function _rename() { if (_valid) accept() }
    onAccepted: {
        var n = nameField.text.trim().substring(0, maxLength)
        if (n.length > 0) nameChosen(n)
    }

    onOpened: {
        var ok = standardButton(Dialog.Ok)
        if (ok) ok.enabled = Qt.binding(function() { return dlg._valid })
        nameField.text = initName
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    ColumnLayout {
        spacing: dlg._px(22)

        // One line, the action and the profile (S9's rule).
        Label {
            textFormat: Text.PlainText
            text: qsTr("Rename %1").arg(dlg.initName)
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            elide: Text.ElideRight
            Layout.maximumWidth: dlg._px(520)
            Layout.alignment: Qt.AlignHCenter
        }

        TextField {
            id: nameField
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: dlg._px(360)
            implicitHeight: dlg._px(48)
            maximumLength: dlg.maxLength
            color: Theme.text
            selectionColor: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
            selectedTextColor: Theme.text
            font.family: Theme.family
            font.pixelSize: Theme.pxTitle
            font.bold: true
            horizontalAlignment: TextInput.AlignHCenter
            focus: true
            background: ReliefFill {
                radius: dlg._px(8)
                hot: nameField.activeFocus
            }
            // The pad's A opens the on-screen keyboard; Enter on a keyboard renames.
            Keys.onReturnPressed: function(event) { if (!nameKeyboard.offer(event)) dlg._rename() }
            Keys.onEnterPressed:  function(event) { if (!nameKeyboard.offer(event)) dlg._rename() }
            Keys.onSpacePressed:  function(event) { event.accepted = nameKeyboard.offer(event) }
        }

        Label {
            text: qsTr("%1 characters at most").arg(dlg.maxLength)
            font.family: Theme.family
            font.pixelSize: Theme.pxCaption
            color: Theme.text3
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: -dlg._px(12)
        }
    }

    VirtualKeyboard {
        id: nameKeyboard
        target: nameField
        mode: "text"
        appShell: dlg.appShell
        liftDialog: dlg
        onAccepted: { close(); dlg._rename() }
    }
}
