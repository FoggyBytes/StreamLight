import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

import ComputerManager 1.0
import InputHints 1.0

// Add a host by address (S15, Marcello 03/12/2026, variant A «Resta aperto» of
// docs/mockups/serie/aggiungi): one popup for the whole thing. Add searches INSIDE it — the field
// greyed, a spinner and «Looking for …» — and a failure shows there too, under the field, so the
// address can be corrected and tried again. It used to close on Add, show nothing for the ~20 s the
// search takes, then open «Error · Could not connect to that host» with Help to Moonlight's guide.
//
// On the app's dialog (NavigableDialog), as Rename: the status bar, the field's A, the on-screen
// keyboard with the dialog standing above it. Add has the Apply role, so it does not close the
// dialog; Close while searching lets the search go on — a success just adds the host, a failure
// becomes a notice (`notify`).
//
// ComputerManager.addNewHostManually takes an IP (v4 or v6), a computer name, and a port after
// either, hence the line under the field.
NavigableDialog {
    id: dlg

    // Set by HomeScreen: a failure that arrives after the dialog was closed.
    property var notify: null

    property string _address: ""
    property bool _searching: false
    property string _failure: ""        // the line in red, "" = none
    property string _failureWhat: ""    // the sentence under it

    holdOnOutsideClick: true
    standardButtons: _searching ? Dialog.Close : (Dialog.Apply | Dialog.Cancel)
    acceptText: qsTr("Add")
    fieldHint: _searching ? "" : InputHints.padActive ? qsTr("Edit") : qsTr("Add")
    onFieldActivated: { if (InputHints.padActive) ipKeyboard.open(); else dlg._commit() }
    keyboard: ipKeyboard

    onApplied: _commit()
    onButtonsUp: if (!_searching) ipField.forceActiveFocus()
    // Add has the Apply role so that it does not close the dialog; Windows' button order puts Apply
    // after Cancel, the Mac order before it — Add | Cancel, as every other dialog.
    Component.onCompleted: if (footer) footer.buttonLayout = DialogButtonBox.MacLayout

    function _commit() {
        var t = ipField.text.trim()
        if (t.length === 0 || _searching) return
        _address = t
        _failure = ""
        _failureWhat = ""
        _searching = true
        _focusClose.restart()
        ComputerManager.addNewHostManually(t)
    }

    // From HomeScreen.addComplete: the answer to the search this dialog started.
    function addFinished(success, portBlocking) {
        if (!_searching) return
        _searching = false
        if (success) {
            if (visible) close()
            return
        }
        if (!visible) {
            if (notify) notify(qsTr("Couldn't add %1").arg(_address))
            return
        }
        _failure = qsTr("Couldn't reach %1").arg(_address)
        _failureWhat = portBlocking
            ? qsTr("This network is blocking StreamLight: streaming over the Internet may not work here")
            : qsTr("Check the address, and that the host is on with its streaming server running")
        Qt.callLater(function() { ipField.forceActiveFocus(); ipField.selectAll() })
    }

    // The Close button exists only once the button box has rebuilt for the new standardButtons, and
    // the old Add button, deleted later, hands the focus to the box as it goes: a beat after both.
    Timer {
        id: _focusClose
        interval: 120
        onTriggered: {
            var b = dlg.footer ? dlg.footer.standardButton(DialogButtonBox.Close) : null
            if (b) b.forceActiveFocus(Qt.TabFocus)
        }
    }

    onAboutToShow: {
        _failure = ""
        _failureWhat = ""
        if (!_searching) ipField.clear()
    }
    onOpened: ipField.forceActiveFocus()

    ColumnLayout {
        spacing: dlg._px(18)

        Label {
            text: qsTr("Add a host")
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            Layout.alignment: Qt.AlignHCenter
        }

        TextField {
            id: ipField
            enabled: !dlg._searching
            opacity: dlg._searching ? 0.5 : 1
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: dlg._px(360)
            implicitHeight: dlg._px(48)
            color: Theme.text
            selectionColor: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
            selectedTextColor: Theme.text
            font.family: Theme.family
            font.pixelSize: Theme.pxTitle
            font.bold: true
            horizontalAlignment: TextInput.AlignHCenter
            inputMethodHints: Qt.ImhPreferNumbers | Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
            focus: true

            // 9.0.0 (25/11/2026): the app's own glass (ReliefFill) — no grey line at rest, no shadow, the neon focus.
            background: ReliefFill {
                radius: dlg._px(8)
                hot: ipField.activeFocus
            }

            // A new address clears the last failure.
            onTextEdited: { dlg._failure = ""; dlg._failureWhat = "" }

            // The pad's A opens the on-screen keyboard (8.0.0); Enter on a keyboard adds.
            Keys.onReturnPressed: function(event) { if (!ipKeyboard.offer(event)) dlg._commit() }
            Keys.onEnterPressed:  function(event) { if (!ipKeyboard.offer(event)) dlg._commit() }
            Keys.onSpacePressed:  function(event) { event.accepted = ipKeyboard.offer(event) }
            // Down to the buttons, as the D-pad expects.
            Keys.onDownPressed: { var b = dlg.standardButton(Dialog.Apply); if (b) b.forceActiveFocus(Qt.TabFocus) }
        }

        // What can go in the field (idle), the search (searching), or what failed and what to do.
        Label {
            visible: !dlg._searching && dlg._failure.length === 0
            text: qsTr("IP address or computer name")
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            color: Theme.text2
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: -dlg._px(8)
        }

        Row {
            visible: dlg._searching
            spacing: dlg._px(10)
            Layout.alignment: Qt.AlignHCenter
            Spinner {
                width: dlg._px(22); height: dlg._px(22)
                running: dlg._searching
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("Looking for %1…").arg(dlg._address)
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                color: Theme.text2
            }
        }

        Row {
            visible: dlg._failure.length > 0
            spacing: dlg._px(8)
            Layout.alignment: Qt.AlignHCenter
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: "✗"
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                color: Theme.danger
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: dlg._failure
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                color: Theme.danger
            }
        }

        Label {
            visible: dlg._failureWhat.length > 0
            text: dlg._failureWhat
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            color: Theme.text2
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: dlg._px(440)
            Layout.topMargin: -dlg._px(10)
        }
    }

    VirtualKeyboard {
        id: ipKeyboard
        target: ipField
        mode: "address"
        appShell: dlg.appShell
        liftDialog: dlg
        onAccepted: { close(); dlg._commit() }
    }
}
