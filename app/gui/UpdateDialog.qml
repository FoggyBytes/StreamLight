import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

// Remote "Update host" dialog. Drives the host's Windows Update via StreamTweak:
// scan → classified list → scope choice → install → reboot. State is fed in live by
// HomeScreen (which polls the host); this is just the view + the scope/confirm controls.
//
// S18 (Marcello, 03/12/2026, variant B «Per gruppo» of docs/mockups/serie/aggiorna): on the app's
// dialog (NavigableDialog) with the status bar; «Update FOGGY»; the updates under one heading per
// kind, one line each; icons from Windows' icon font instead of emoji; wide for the list, as before
// (names are never cut: a long one wraps), and as narrow as its content in the other phases (it
// used to stretch across the window for one line).
//
// "Hide" backgrounds the dialog (the host keeps working; a status-bar chip stays and RB
// reopens it). "Cancel"/"Close" clears the job. There is deliberately NO cancel once the
// install has started — aborting Windows Update mid-way is what corrupts it.
NavigableDialog {
    id: dlg

    // ── Live state (bound from HomeScreen's update job) ───────────────────────
    property string hostName: ""
    property string phase: "IDLE"     // CHECKING|CHECK_READY|NO_UPDATES|DOWNLOADING|INSTALLING|REBOOTING|DONE|ERROR
    property string message: ""
    property string errorText: ""
    property var    updates: []       // [{title,kb,category,sizeMb,selectable}]
    property var    counts: ({})      // {security,defender,optional,upgrade}

    // ── Signals to HomeScreen ─────────────────────────────────────────────────
    signal install(string scope)      // scope: "SEC" | "ALL"
    signal hideRequested()            // background (keep job running)
    signal dismissed()                // clear the job

    readonly property bool _picking: phase === "CHECK_READY"
    readonly property bool _working: phase === "DOWNLOADING" || phase === "INSTALLING" || phase === "REBOOTING"
    readonly property bool _terminal: phase === "DONE" || phase === "NO_UPDATES" || phase === "ERROR"

    // The buttons per phase. Install has the Apply role (it does not close: the dialog follows the
    // job); the one way out is Cancel / Hide / Close, all three the reject role, told apart below.
    standardButtons: _picking ? (Dialog.Apply | Dialog.Cancel)
                   : _terminal ? Dialog.Close
                   : Dialog.Cancel
    acceptText: qsTr("Install")
    rejectText: _working ? qsTr("Hide") : ""
    holdOnOutsideClick: true
    Component.onCompleted: if (footer) footer.buttonLayout = DialogButtonBox.MacLayout

    onApplied: install(scopeSel.currentIndex === 1 ? "ALL" : "SEC")
    // B and the button alike: while it works the job goes on behind (Hide); otherwise it is over.
    onRejected: { if (_working) hideRequested(); else dismissed() }
    onButtonsUp: if (_picking) scopeSel.forceActiveFocus()

    // Keep the gamepad/keyboard cursor inside the dialog: the selector while choosing, otherwise
    // the one button. A beat after the phase changes: the button box rebuilds, and the old buttons,
    // deleted later, hand the focus to the box as they go.
    Timer {
        id: _focusForPhase
        interval: 120
        onTriggered: {
            if (dlg._picking) { scopeSel.forceActiveFocus(); return }
            var b = dlg.footer ? dlg.footer.standardButton(dlg._terminal ? Dialog.Close : Dialog.Cancel) : null
            if (b) b.forceActiveFocus(Qt.TabFocus)
        }
    }
    onPhaseChanged: _focusForPhase.restart()
    onOpened: _focusForPhase.restart()

    // Windows' icon font, as the dock's badges (Segoe Fluent Icons on 11, MDL2 Assets on 10).
    readonly property string _iconFamily: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
                                          ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"

    function _fmtSize(mb) {
        if (mb <= 0) return ""
        return mb >= 1024 ? (mb / 1024).toFixed(1) + " GB" : mb + " MB"
    }
    readonly property var _groups: [
        { k: "security", title: qsTr("Security"),        glyph: "" },   // Lock
        { k: "defender", title: qsTr("Defender"),        glyph: "" },   // Shield
        { k: "optional", title: qsTr("Optional"),        glyph: "" },   // Settings
        { k: "upgrade",  title: qsTr("Run on the host"), glyph: "" }    // Up
    ]
    function _of(k) {
        var out = []
        for (var i = 0; i < updates.length; ++i) {
            var c = updates[i].category
            if (c === k || (k === "security" && c !== "defender" && c !== "optional" && c !== "upgrade"))
                out.push(updates[i])
        }
        return out
    }

    ColumnLayout {
        spacing: dlg._px(16)

        Label {
            // Plain text: a name from the host, never markup (8.5.0, security review).
            textFormat: Text.PlainText
            text: dlg.hostName.length > 0 ? qsTr("Update %1").arg(dlg.hostName) : qsTr("Update the host")
            font.family: Theme.family; font.pixelSize: Theme.pxH2; font.weight: Font.DemiBold
            color: Theme.text
            Layout.alignment: Qt.AlignHCenter
        }

        // ── Checking ──────────────────────────────────────────────────────────
        Row {
            visible: dlg.phase === "CHECKING"
            spacing: dlg._px(10)
            Layout.alignment: Qt.AlignHCenter
            Spinner {
                width: dlg._px(22); height: dlg._px(22)
                running: dlg.phase === "CHECKING"
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("Looking for updates on %1…").arg(dlg.hostName)
                font.family: Theme.family; font.pixelSize: Theme.pxBody; color: Theme.text2
            }
        }

        // ── The updates found, by kind, and the scope ─────────────────────────
        ColumnLayout {
            visible: dlg._picking
            // Wide, as before (Marcello, 03/12/2026): narrower, the updates' names were cut.
            Layout.preferredWidth: Math.min(dlg._px(1040), (Overlay.overlay ? Overlay.overlay.width : dlg._px(1040)) - dlg._px(96) - 2 * dlg.padding)
            spacing: dlg._px(12)

            // The list in an Item of its own, so the scroll bar can stand beside it without being
            // placed by the ColumnLayout (anchors on a layout's child are undefined behaviour).
            Item {
                id: listBox
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Math.round(420 * Theme.k), groupsCol.implicitHeight)
            Flickable {
                id: listFlick
                anchors.fill: parent
                contentHeight: groupsCol.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ThemedScrollBar {
                    parent: listBox
                    anchors.left: parent.right
                    anchors.leftMargin: dlg._px(6)
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                }

                Column {
                    id: groupsCol
                    width: listFlick.width
                    spacing: dlg._px(12)
                    Repeater {
                        model: dlg._groups
                        delegate: Column {
                            id: grp
                            readonly property var items: dlg._of(modelData.k)
                            readonly property bool upgrade: modelData.k === "upgrade"
                            visible: items.length > 0
                            width: groupsCol.width
                            spacing: dlg._px(6)
                            Label {
                                text: modelData.title.toUpperCase() + " · " + grp.items.length
                                font.family: Theme.family; font.pixelSize: Theme.pxCaption
                                font.bold: true; font.letterSpacing: 1.4 * dlg._u
                                color: grp.upgrade ? Theme.warning : Theme.text3
                            }
                            Repeater {
                                model: grp.items
                                delegate: Rectangle {
                                    width: grp.width
                                    implicitHeight: lines.implicitHeight + dlg._px(16)
                                    radius: dlg._px(8)
                                    // A wash; the version of Windows that only the host can install in amber.
                                    color: grp.upgrade ? Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.10)
                                                       : Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.06)
                                    Label {
                                        id: icon
                                        x: dlg._px(14); y: dlg._px(9)
                                        text: modelData.category === "upgrade" ? ""
                                            : modelData.category === "defender" ? ""
                                            : modelData.category === "optional" ? "" : ""
                                        font.family: dlg._iconFamily
                                        font.pixelSize: Math.round(16 * Theme.k)
                                        color: grp.upgrade ? Theme.warning : Theme.text2
                                    }
                                    Column {
                                        id: lines
                                        x: dlg._px(44); y: dlg._px(8)
                                        width: parent.width - x - dlg._px(14)
                                        spacing: dlg._px(2)
                                        Label {
                                            width: parent.width
                                            // Plain text: a name from the host, never markup (8.5.0, security review).
                                            textFormat: Text.PlainText
                                            text: modelData.title
                                            // Never cut (03/12/2026): a name too long for the line wraps.
                                            wrapMode: Text.Wrap
                                            font.family: Theme.family; font.pixelSize: Theme.pxSmall
                                            color: grp.upgrade ? Theme.warning : Theme.text
                                        }
                                        // KB number · download size. The size is hidden for Defender/definition
                                        // updates: WUA reports the full-base worst case there (often >1 GB), which
                                        // wildly over-states the small delta that actually downloads.
                                        Label {
                                            text: {
                                                var parts = []
                                                if (modelData.kb && modelData.kb.length) parts.push(modelData.kb)
                                                var sz = modelData.category === "defender" ? "" : dlg._fmtSize(modelData.sizeMb)
                                                if (sz) parts.push(sz)
                                                if (grp.upgrade) parts.push(qsTr("run it on the host"))
                                                return parts.join(" · ")
                                            }
                                            visible: text.length > 0
                                            font.family: Theme.family; font.pixelSize: Theme.pxCaption; color: Theme.text3
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            }

            Label {
                text: qsTr("The host restarts by itself if an update needs it")
                font.family: Theme.family; font.pixelSize: Theme.pxCaption; color: Theme.text2
                Layout.alignment: Qt.AlignHCenter
            }

            SegmentedSelector {
                id: scopeSel
                Layout.alignment: Qt.AlignHCenter
                labels: [qsTr("Security + Defender"), qsTr("All updates")]
                currentIndex: 0
                Keys.onDownPressed: function(event) {
                    var b = dlg.footer ? dlg.footer.standardButton(Dialog.Apply) : null
                    if (b) b.forceActiveFocus(Qt.TabFocus)
                    event.accepted = true
                }
            }
        }

        // ── Working (download / install / reboot) ─────────────────────────────
        ColumnLayout {
            visible: dlg._working
            Layout.preferredWidth: Math.round(520 * Theme.k)
            spacing: dlg._px(12)
            Label {
                textFormat: Text.PlainText
                text: dlg.message
                font.family: Theme.family; font.pixelSize: Theme.pxBody; color: Theme.text
                Layout.alignment: Qt.AlignHCenter
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            /*
             * Indeterminate in every phase, download included.
             *
             * ⚠️ The host does send a download percentage and it is not worth showing. It is
             * computed between files — the service sets it, then blocks in Download() until
             * that file is finished — so with a single update, which is the ordinary case, it
             * reads 0% for the whole download and then jumps to installing. The weights come
             * from MaxDownloadSize, the declared maximum rather than what is actually
             * transferred, so even with several updates the steps do not mean much.
             *
             * A real figure needs WUA's COM progress callbacks, which §26 rejected as fragile
             * from a session-0 service. A bar that says "something is happening" is honest;
             * a number that stands still is not.
             */
            ProgressBar {
                Layout.fillWidth: true
                indeterminate: true
            }
        }

        // ── Terminal (done / none / error) ────────────────────────────────────
        ColumnLayout {
            visible: dlg._terminal
            Layout.preferredWidth: Math.round(520 * Theme.k)
            spacing: dlg._px(8)
            Row {
                spacing: dlg._px(10)
                Layout.alignment: Qt.AlignHCenter
                Item {
                    width: dlg._px(26); height: dlg._px(26)
                    anchors.verticalCenter: parent.verticalCenter
                    // A finished job draws its check (7.0.0) instead of printing one.
                    SuccessTick {
                        anchors.centerIn: parent
                        size: dlg._px(18)
                        visible: dlg._terminal && dlg.phase !== "ERROR"
                        onVisibleChanged: if (visible) play()
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: dlg.phase === "ERROR"
                        text: "✗"
                        font.family: Theme.family; font.pixelSize: Theme.pxBody
                        color: Theme.danger
                    }
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: dlg.message
                    font.family: Theme.family; font.pixelSize: Theme.pxBody
                    color: dlg.phase === "ERROR" ? Theme.danger : Theme.text
                }
            }
            Label {
                visible: dlg.phase === "ERROR" && dlg.errorText.length > 0
                textFormat: Text.PlainText
                text: dlg.errorText
                font.family: Theme.family; font.pixelSize: Theme.pxCaption; color: Theme.text2
                Layout.alignment: Qt.AlignHCenter
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
        }
    }
}
