import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

// The StreamTweak access PIN, shown while a host's approval is pending (S17, Marcello 03/12/2026):
// built as Pair — the app's dialog (NavigableDialog) with the status bar, the title the action and
// its object, one sentence, the PIN in the accent box, «Not now» to put it away. A refusal is said
// INSIDE the popup: the PIN greyed, «✗ FOGGY denied access», how to ask again, Close. It was a
// hand-made Popup of fixed height with a kicker, the host's address in the sentence, a line on what
// access is for and «Dismiss».
//
// What a close means is the caller's business: HomeScreen records a close while the request is
// still pending as a dismissal (see its onClosed), so this file only draws and offers the way out.
NavigableDialog {
    id: dlg

    property string pin: ""
    property string hostName: ""

    property bool _denied: false

    // A request (again) pending: back to the PIN.
    function showPending() {
        _denied = false
        if (!visible) open()
        _focusButton.restart()
    }
    // The host said no while the popup was up.
    function showDenied() {
        _denied = true
        _focusButton.restart()
    }

    standardButtons: _denied ? Dialog.Close : Dialog.Cancel
    rejectText: _denied ? "" : qsTr("Not now")

    // The button box rebuilds when standardButtons changes and the old button, deleted later,
    // hands the focus to the box as it goes: a beat after both (as Add a host and Pair).
    Timer {
        id: _focusButton
        interval: 120
        onTriggered: {
            var b = dlg.footer ? dlg.footer.standardButton(dlg._denied ? Dialog.Close : Dialog.Cancel) : null
            if (b) b.forceActiveFocus(Qt.TabFocus)
        }
    }
    onOpened: _focusButton.restart()

    ColumnLayout {
        spacing: dlg._px(18)

        Label {
            textFormat: Text.PlainText
            text: qsTr("Allow access on %1").arg(dlg.hostName)
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            elide: Text.ElideRight
            Layout.maximumWidth: dlg._px(520)
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            visible: !dlg._denied
            textFormat: Text.PlainText
            text: qsTr("Check this PIN matches the one on %1, then approve there").arg(dlg.hostName)
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
            color: Theme.text2
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: dlg._px(520)
        }

        Rectangle {
            opacity: dlg._denied ? 0.45 : 1
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: dlg._px(4)
            implicitWidth:  pinText.implicitWidth  + dlg._px(64)
            implicitHeight: pinText.implicitHeight + dlg._px(28)
            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.08)
            border.color: Theme.ink
            border.width: 2
            radius: dlg._px(12)

            // The one place the monospaced face survives: these four digits exist to be read off
            // one screen and compared against another, and a 1 that looks like an l is precisely
            // the failure a monospaced face exists to prevent.
            Label {
                id: pinText
                anchors.centerIn: parent
                text: dlg.pin
                font.family: Theme.monoFamily
                font.pixelSize: dlg._px(64 * Theme.fontScale)
                font.bold: true
                font.letterSpacing: 10 * dlg._u
                color: Theme.ink
            }
        }

        Row {
            visible: dlg._denied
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
                text: qsTr("%1 denied access").arg(dlg.hostName)
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                color: Theme.danger
            }
        }

        Label {
            visible: dlg._denied
            text: qsTr("Ask again from the StreamTweak section, in Setup")
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            color: Theme.text2
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: -dlg._px(10)
        }
    }
}
