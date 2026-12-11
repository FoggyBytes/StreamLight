import QtQuick
import QtQuick.Controls

// "Put the host's link speed back?" — asked on returning to the host list after a session,
// and only when the host says it is still on a speed this client asked for.
//
// It is a question rather than something that just happens because the answer genuinely
// depends on what the user does next: putting the link back costs about twenty seconds, and
// twenty more to match it again on the next launch. Someone about to stream again wants it
// left alone; someone finished for the evening wants their network back.
//
// S14 (Marcello, 03/12/2026): on the app's own message dialog, as Delete host — the title the
// action and its object, one sentence on the state, Restore | Keep it, the focus on Keep it
// (the answer that changes nothing, via NavigableMessageDialog's last button), A/B in the
// status bar. The "LINK SPEED" kicker is gone.
NavigableMessageDialog {
    id: dlg

    property string hostName: ""
    property int    pcIndex: -1

    signal restoreChosen(int index)

    headerText: qsTr("Restore %1's link speed").arg(hostName)
    text: qsTr("It is still on the speed matched for streaming")
    closePolicy: Popup.CloseOnEscape
    standardButtons: Dialog.Ok | Dialog.Cancel
    acceptText: qsTr("Restore")
    rejectText: qsTr("Keep it")

    onAccepted: restoreChosen(pcIndex)
}
