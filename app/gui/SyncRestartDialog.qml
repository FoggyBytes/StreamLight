import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

// The Library tab's Sync and restart (8.0.0): ask, then follow the host through its steps, then
// say how it went. The same kind of job as Update host — the host works, the client watches.
//
// S44 (08/12/2026, Marcello): on the app's popup (NavigableDialog), as Update host (S18) and Set up
// a TV (S39) — it was a Popup drawn on its own. The footer follows the step: Sync and restart |
// Cancel to ask, Hide while the host works, Close once it is over or cannot start. Lines without
// full stops, no «⚠» (an error is red), the title is the action and its object (G7 D3).
//
// The state comes in live from LibraryTab, which polls the host; this is only the view. Hide
// leaves the job running on the host; there is no cancel once it has started — a server stopped
// half-way is worse than one restarted.
NavigableDialog {
    id: pop

    // ── Live state (bound from LibraryTab) ────────────────────────────────────
    property string hostName: ""
    property string server: ""
    property string mode: "ask"       // ask · blocked · progress · done · failed
    property string reason: ""        // blocked: why it cannot start
    property bool   steamWarning: false
    // ask: seconds since the last Sync and restart ended, while the host counts it as recent; -1 when
    // not (StreamTweak 10.5.0 — the confirmation that took the place of «try again in N s»).
    property int    recentS: -1
    property string stepText: ""      // progress: the step under way
    property int    stepNumber: 0     // progress: 1-5
    property int    elapsedS: 0
    property string resultText: ""    // done / failed

    signal confirmed()

    readonly property bool _working: mode === "progress"
    readonly property bool _terminal: mode === "done" || mode === "failed" || mode === "blocked"

    // Sync and restart has the Apply role: it does not close, the popup follows the job. The one
    // way out is Cancel / Hide / Close, told apart by the step.
    standardButtons: mode === "ask" ? (Dialog.Apply | Dialog.Cancel)
                   : _terminal ? Dialog.Close
                   : Dialog.Cancel
    acceptText: qsTr("Sync and restart")
    rejectText: _working ? qsTr("Hide") : ""
    // Once it has started, a click beside it must not look like a cancel (it would only hide it).
    holdOnOutsideClick: _working
    // LibraryTab puts the focus back on its button itself.
    restoreFocus: false
    // The verb on the left of Cancel: Apply sits after Reject in WinLayout (as in UpdateDialog).
    Component.onCompleted: if (footer) footer.buttonLayout = DialogButtonBox.MacLayout

    onApplied: pop.confirmed()

    // The first control (G1 D9.2: not a destructive confirmation) — a beat after the step changes:
    // the button box rebuilds, and the old buttons hand the focus to the box as they go.
    Timer {
        id: _focusForMode
        interval: 120
        onTriggered: {
            // Cancel when it would run again right after the last one: the host was just offline
            // for a minute (the host's Library page does the same).
            var b = pop.footer ? pop.footer.standardButton(pop.mode === "ask" ? (pop.recentS >= 0 ? Dialog.Cancel : Dialog.Apply)
                                                          : pop._terminal ? Dialog.Close : Dialog.Cancel) : null
            if (b) b.forceActiveFocus(Qt.TabFocus)
        }
    }
    onModeChanged: if (visible) _focusForMode.restart()
    onOpened: _focusForMode.restart()

    implicitWidth: Math.min(pop._px(640), (Overlay.overlay ? Overlay.overlay.width : pop._px(640)) - pop._px(96))

    ColumnLayout {
        width: pop.availableWidth
        spacing: pop._px(18)

        Label {
            text: qsTr("Sync and restart %1").arg(pop.server)
            font.family: Theme.family; font.pixelSize: Theme.pxH2; font.weight: Font.DemiBold
            color: Theme.text
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
        }

        // ── Ask ───────────────────────────────────────────────────────────────
        ColumnLayout {
            visible: pop.mode === "ask"
            Layout.fillWidth: true
            spacing: pop._px(12)
            Label {
                visible: pop.recentS >= 0
                text: qsTr("%1 was synced and restarted %2 s ago · run it again?").arg(pop.server).arg(Math.max(1, pop.recentS))
                font.family: Theme.family; font.pixelSize: Theme.pxBody; color: Theme.warning
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            Label {
                text: qsTr("%1 updates %2's list from its stores · excluded games stay out")
                          .arg(pop.hostName).arg(pop.server)
                font.family: Theme.family; font.pixelSize: Theme.pxBody; color: Theme.text
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            Label {
                text: qsTr("%1 then restarts to show it · about a minute, %2 offline meanwhile")
                          .arg(pop.server).arg(pop.hostName)
                font.family: Theme.family; font.pixelSize: Theme.pxSmall; color: Theme.text2
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            Label {
                visible: pop.steamWarning
                text: qsTr("%1 syncs Steam too, so Steam games would be listed twice · turn one of the two off").arg(pop.server)
                font.family: Theme.family; font.pixelSize: Theme.pxSmall; color: Theme.warning
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
        }

        // ── Working ───────────────────────────────────────────────────────────
        ColumnLayout {
            visible: pop._working
            Layout.fillWidth: true
            spacing: pop._px(12)
            Label {
                text: pop.stepText
                font.family: Theme.family; font.pixelSize: Theme.pxBody; color: Theme.text
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            // Indeterminate, as Windows Update's: the steps take what they take (a scan is seconds
            // or a minute), and a bar that pretends to know would stall and lie.
            ProgressBar {
                Layout.fillWidth: true
                indeterminate: true
            }
            Label {
                text: qsTr("Step %1 of 5 · %2 s").arg(Math.max(1, pop.stepNumber)).arg(pop.elapsedS)
                font.family: Theme.family; font.pixelSize: Theme.pxCaption; color: Theme.text2
                Layout.alignment: Qt.AlignHCenter
            }
        }

        // ── Over (done / failed / cannot start) ───────────────────────────────
        ColumnLayout {
            visible: pop._terminal
            Layout.fillWidth: true
            spacing: pop._px(8)
            SuccessTick {
                Layout.alignment: Qt.AlignHCenter
                size: pop._px(30)
                visible: pop.mode === "done"
                onVisibleChanged: if (visible) play()
            }
            Label {
                text: pop.mode === "blocked" ? pop.reason : pop.resultText
                font.family: Theme.family; font.pixelSize: Theme.pxBody
                color: pop.mode === "done" ? Theme.inkText : Theme.danger
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
        }
    }
}
