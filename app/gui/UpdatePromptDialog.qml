import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.3
import Theme 1.0

// "A new version is out" — offered at startup, once per launch, when AppUpdate finds a newer
// release with an installer to update with (AppUpdate::shouldPrompt). Opened by AppShell.
//
// It only points the way: Go to Settings opens Settings → About, where Update now is, and nothing
// is downloaded or installed from here. Skip this version stops the prompt for this version (and
// older); a newer release is offered again.
//
// S19 (Marcello, 03/12/2026): on the app's dialog (NavigableDialog) with the status bar; one title;
// «Go to Settings | Skip this version | Not now» — the «don't remind me» check box became a button,
// one press on the pad. It was a hand-made Popup with two titles, a check box and Yes / No.
// AppShell answers accepted (go), discarded (skip) and rejected (not now, B included).
NavigableDialog {
    id: dlg

    property string latestVersion: ""

    standardButtons: Dialog.Ok | Dialog.Discard | Dialog.Cancel
    acceptText: qsTr("Go to Settings")
    discardText: qsTr("Skip this version")
    rejectText: qsTr("Not now")
    // AppShell puts the focus where the answer leads (Update now, or back on the page).
    restoreFocus: false
    // A Connections, not onDiscarded: AppShell's instance writes its own onDiscarded, which would
    // replace one declared here, and the dialog must close either way.
    Connections { target: dlg; function onDiscarded() { dlg.close() } }

    // The focus on Go to Settings: no answer changes anything on its own.
    Timer {
        id: _focusGo
        interval: 120
        onTriggered: { var b = dlg.footer ? dlg.footer.standardButton(Dialog.Ok) : null; if (b) b.forceActiveFocus(Qt.TabFocus) }
    }
    onOpened: _focusGo.restart()

    ColumnLayout {
        spacing: dlg._px(12)
        // As wide as the slab: the buttons can be wider than the words, and the title is centred on the slab.
        width: parent ? parent.width : implicitWidth
        Label {
            text: qsTr("StreamLight %1 is available").arg(dlg.latestVersion)
            font.family: Theme.family; font.pixelSize: Theme.pxH2; font.weight: Font.DemiBold
            color: Theme.text
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
        }
    }
}
