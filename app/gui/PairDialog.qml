import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

// Pairing with a host (S16, Marcello 03/12/2026, docs/mockups/serie/abbina): on the app's dialog
// (NavigableDialog) with the status bar; the title the action and its object, one sentence, the PIN
// in the accent as before (variant B), «Closes by itself once paired» in small. A failure stays
// INSIDE the popup, as Add a host: the PIN greyed, what went wrong in red, Try again (a new PIN,
// pairing started again — `tryAgain`, handled by HomeScreen) | Cancel. It was a hand-made Popup with
// a kicker and three sentences; a failure closed it and opened «Error» with Help.
NavigableDialog {
    id: dlg

    property string pin: "0000"
    property string pcName: ""
    property string pcUuid: ""

    // HomeScreen starts a new pairing with a new PIN.
    signal tryAgain()

    property string _failure: ""        // "" = pairing in progress
    property string _failureWhat: ""

    holdOnOutsideClick: true
    standardButtons: _failure.length > 0 ? (Dialog.Apply | Dialog.Cancel) : Dialog.Cancel
    acceptText: qsTr("Try again")
    onApplied: tryAgain()
    // Try again keeps the dialog open (Apply role); the Mac order puts it before Cancel.
    Component.onCompleted: if (footer) footer.buttonLayout = DialogButtonBox.MacLayout

    // A new pairing: back to the PIN.
    function started(newPin) {
        pin = newPin
        _failure = ""
        _failureWhat = ""
        _focusButton.which = Dialog.Cancel
        _focusButton.restart()
    }

    // The answer ComputerManager gives (its English text), turned into a line and what to do.
    function failed(error) {
        var e = String(error)
        if (e.indexOf("PIN") >= 0 && e.indexOf("match") >= 0) {
            _failure = qsTr("The PIN didn't match")
            _failureWhat = qsTr("Try again for a new PIN")
        } else if (e.indexOf("previous session") >= 0) {
            _failure = qsTr("A session is still running on the host")
            _failureWhat = qsTr("Quit the game on the host, then try again")
        } else if (e.indexOf("already in progress") >= 0) {
            _failure = qsTr("Another pairing is in progress")
            _failureWhat = qsTr("Finish or cancel it on the host, then try again")
        } else {
            _failure = qsTr("Couldn't pair")
            _failureWhat = e.length > 0 ? e : qsTr("Try again for a new PIN")
        }
        _focusButton.which = Dialog.Apply
        _focusButton.restart()
    }

    // The buttons exist only once the box has rebuilt for the new standardButtons, and the old ones,
    // deleted later, hand the focus to the box as they go: a beat after both (as Add a host).
    Timer {
        id: _focusButton
        property int which: Dialog.Cancel
        interval: 120
        onTriggered: {
            var b = dlg.footer ? dlg.footer.standardButton(which) : null
            if (b) b.forceActiveFocus(Qt.TabFocus)
        }
    }

    onAboutToShow: { _failure = ""; _failureWhat = "" }
    onOpened: { _focusButton.which = Dialog.Cancel; _focusButton.restart() }

    ColumnLayout {
        spacing: dlg._px(18)

        Label {
            textFormat: Text.PlainText
            text: dlg.pcName.length > 0 ? qsTr("Pair with %1").arg(dlg.pcName) : qsTr("Pair with the host")
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            elide: Text.ElideRight
            Layout.maximumWidth: dlg._px(520)
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            visible: dlg._failure.length === 0
            text: qsTr("Enter this PIN in the host's streaming server")
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
            color: Theme.text2
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: dlg._px(520)
        }

        Rectangle {
            opacity: dlg._failure.length > 0 ? 0.45 : 1
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: dlg._px(4)
            implicitWidth:  pinText.implicitWidth  + dlg._px(64)
            implicitHeight: pinText.implicitHeight + dlg._px(28)
            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.08)
            border.color: Theme.ink
            border.width: 2
            radius: dlg._px(12)

            Label {
                id: pinText
                anchors.centerIn: parent
                text: dlg.pin
                // The one place monospace survives the 5.0.0 unification onto DM Sans. These
                // four digits exist to be read off this screen and compared against another,
                // and a 1 that looks like an l is exactly the failure a monospaced face is for.
                font.family: Theme.monoFamily
                font.pixelSize: dlg._px(64 * Theme.fontScale)
                font.bold: true
                font.letterSpacing: 10 * dlg._u
                color: Theme.ink
            }
        }

        Label {
            visible: dlg._failure.length === 0
            text: qsTr("Closes by itself once paired")
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            color: Theme.text3
            Layout.alignment: Qt.AlignHCenter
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
            textFormat: Text.PlainText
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
}
