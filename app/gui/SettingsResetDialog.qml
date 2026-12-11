import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.3
import Theme 1.0

// Shown once, on the first launch after upgrading from a build that shared Moonlight's
// settings store (5.3.0 and earlier). From 5.4.0 StreamLight has its own store and
// nothing carries over, so the app comes up with no hosts and default settings.
//
// This exists because that is indistinguishable from a fault. The app never shows its
// changelog at runtime, so README and release notes reach nobody at the moment the
// empty host list appears — this is the only channel that does. See storereset.h.
//
// It states what happened, what to do about it, and that nothing was destroyed. The
// reasoning belongs in the changelog, not on screen.
//
// S19 (Marcello, 03/12/2026): on the app's dialog (NavigableDialog) with the status bar, the
// «SETTINGS» kicker gone, Close. Any close is the acknowledgement (HomeScreen's onClosed), so B
// may close it too.
NavigableDialog {
    id: dlg

    standardButtons: Dialog.Ok
    holdOnOutsideClick: true

    Timer {
        id: _focusClose
        interval: 120
        onTriggered: { var b = dlg.footer ? dlg.footer.standardButton(Dialog.Ok) : null; if (b) b.forceActiveFocus(Qt.TabFocus) }
    }
    onOpened: _focusClose.restart()

    ColumnLayout {
        spacing: dlg._px(14)
        // As wide as the slab: the buttons can be wider than the words, and the title is centred on the slab.
        width: parent ? parent.width : implicitWidth

        Label {
            text: qsTr("Your settings start fresh")
            font.family: Theme.family; font.pixelSize: Theme.pxH2; font.weight: Font.DemiBold
            color: Theme.text
            Layout.alignment: Qt.AlignHCenter
        }

        // ⚠️ Three steps, not two. The third is the one that reads as a fault — everything works
        // and the bridge just stays silent, because a freshly discovered host record starts
        // with the integration off (nvcomputer.cpp), like any new host.
        Column {
            Layout.alignment: Qt.AlignHCenter
            spacing: dlg._px(6)
            Repeater {
                model: [ qsTr("Pair your hosts again"),
                         qsTr("If you use StreamTweak, approve this device on the host"),
                         qsTr("Turn StreamTweak back on for each host: its StreamTweak button, then Setup") ]
                delegate: Row {
                    spacing: dlg._px(10)
                    Label {
                        text: (index + 1) + "."
                        font.family: Theme.family; font.pixelSize: Theme.pxBody
                        color: Theme.text3
                    }
                    Label {
                        text: modelData
                        font.family: Theme.family; font.pixelSize: Theme.pxBody
                        color: Theme.text
                    }
                }
            }
        }

        Label {
            text: qsTr("Nothing was deleted: the old settings are still where they were")
            font.family: Theme.family; font.pixelSize: Theme.pxSmall
            color: Theme.text2
            Layout.alignment: Qt.AlignHCenter
        }
    }
}
