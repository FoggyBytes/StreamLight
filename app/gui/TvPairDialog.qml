import Theme 1.0
import TvLink 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

// Settings → TV (8.4.0): pairing an LG TV with this PC. Look for TVs, pick one (A on it pairs),
// then the TV asks — Allow is pressed with the TV's own remote — and the dialog moves on by itself.
//
// S39 (08/12/2026, Marcello): on the app's popup (NavigableDialog), as Update host (S18) — the
// footer's buttons follow the step: Cancel while looking and waiting, Look again | Cancel when
// nothing answered or the pairing failed, Close once paired. Lines without full stops, no «⚠».
//
// The work is the service's (TvLink); this only follows TvLink's state. Cancel while the TV is
// asking hangs up the pipe, and the service stops waiting.
NavigableDialog {
    id: pop

    // Opened by SettingsScreen.devTvPair with a step drawn as it would be ("search", "choose",
    // "prompt", "none", "done", "failed"): nothing is looked for or paired.
    property string devMode: ""

    readonly property string mode: devMode.length > 0 ? devMode
                                 : TvLink.searching ? "search"
                                 : TvLink.pairState === TvLink.PairConnecting ? "connecting"
                                 : TvLink.pairState === TvLink.PairPrompt ? "prompt"
                                 : TvLink.pairState === TvLink.PairDone ? "done"
                                 : TvLink.pairState === TvLink.PairFailed ? "failed"
                                 : TvLink.found.length > 0 ? "choose"
                                 : "none"
    readonly property bool _waiting: mode === "search" || mode === "connecting" || mode === "prompt"
    readonly property bool _retry: mode === "none" || mode === "failed"
    readonly property var _found: devMode === "choose" ? [{ name: "LG OLED C5", ip: "192.168.1.20" }] : TvLink.found

    // Two TVs of the same model would read the same: the address tells them apart.
    function _label(tv) {
        var same = 0
        for (var i = 0; i < _found.length; i++)
            if (_found[i].name === tv.name) same++
        return same > 1 ? tv.name + " · " + tv.ip.split(".").pop() : tv.name
    }

    function start() {
        devMode = ""
        TvLink.resetPair()
        TvLink.discover()
        open()
    }

    standardButtons: _retry ? (Dialog.Apply | Dialog.Cancel)
                   : mode === "done" ? Dialog.Close
                   : Dialog.Cancel
    acceptText: _retry ? qsTr("Look again") : ""
    holdOnOutsideClick: true
    // With the cursor on a TV the bar says what A does there (G1 D8.2); on the footer, its own prompts.
    property int _tvFocus: 0
    hintsOverride: _tvFocus > 0 ? [
        { btn: "A", key: "Enter", act: qsTr("Pair"), kind: "pair" },
        { btn: "B", key: "Esc", act: qsTr("Cancel"), kind: "b" }
    ] : null
    onHintAction: function(kind) {
        if (kind === "b") { reject(); return }
        for (var i = 0; i < tvRepeater.count; i++)
            if (tvRepeater.itemAt(i).activeFocus) { tvRepeater.itemAt(i).activated(); break }
    }
    onApplied: { if (devMode.length === 0) { TvLink.resetPair(); TvLink.discover() } }
    onButtonsUp: if (mode === "choose" && tvRepeater.count > 0) tvRepeater.itemAt(tvRepeater.count - 1).forceActiveFocus()
    // B closes it; while pairing, closing is a cancel.
    onAboutToHide: if (devMode.length === 0 && (TvLink.pairState === TvLink.PairConnecting
                                                || TvLink.pairState === TvLink.PairPrompt)) TvLink.cancelPair()
    Connections {
        target: pop
        function onClosed() { pop.devMode = "" }
    }

    Timer {
        id: _focusForMode
        interval: 120
        onTriggered: {
            if (pop.mode === "choose" && tvRepeater.count > 0) { tvRepeater.itemAt(0).forceActiveFocus(); return }
            var b = pop.standardButton(pop._retry ? Dialog.Apply : pop.mode === "done" ? Dialog.Close : Dialog.Cancel)
            if (b) b.forceActiveFocus(Qt.TabFocus)
        }
    }
    onModeChanged: _focusForMode.restart()
    onOpened: _focusForMode.restart()

    implicitWidth: Math.min(pop._px(640), (Overlay.overlay ? Overlay.overlay.width : pop._px(640)) - pop._px(96))

    ColumnLayout {
        // As wide as the popup: with a short line only (one TV found) the column shrank to it and
        // the title stood off centre.
        width: pop.availableWidth
        spacing: pop._px(18)

        Label {
            text: qsTr("Set up a TV")
            font.family: Theme.family; font.pixelSize: Theme.pxH2; font.weight: Font.DemiBold
            color: Theme.text
            Layout.alignment: Qt.AlignHCenter
        }

        // ── Looking, connecting, waiting for Allow ────────────────────────────
        ColumnLayout {
            visible: pop._waiting
            Layout.fillWidth: true
            spacing: pop._px(14)
            Spinner {
                running: pop._waiting && pop.visible
                implicitWidth: pop._px(44); implicitHeight: implicitWidth
                Layout.alignment: Qt.AlignHCenter
            }
            Label {
                text: pop.mode === "search" ? qsTr("Looking for LG TVs on this network…")
                    : pop.mode === "connecting" ? qsTr("Connecting to the TV…")
                    : qsTr("Choose Allow on the TV with its remote")
                font.family: Theme.family; font.pixelSize: Theme.pxBody; color: Theme.text
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            Label {
                visible: pop.mode === "search"
                text: qsTr("LG webOS TVs only · turn the TV on if it is not found")
                font.family: Theme.family; font.pixelSize: Theme.pxSmall; color: Theme.text2
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
        }

        // ── Pick one ──────────────────────────────────────────────────────────
        ColumnLayout {
            visible: pop.mode === "choose"
            Layout.fillWidth: true
            spacing: pop._px(10)
            Label {
                text: pop._found.length === 1 ? qsTr("Found one TV · pair it with this PC?")
                                              : qsTr("Found %1 TVs · which one is this PC plugged into?").arg(pop._found.length)
                font.family: Theme.family; font.pixelSize: Theme.pxBody; color: Theme.text
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            Repeater {
                id: tvRepeater
                model: pop.mode === "choose" ? pop._found : []
                DialogButton {
                    required property var modelData
                    required property int index
                    Layout.alignment: Qt.AlignHCenter
                    text: pop._label(modelData)
                    affirmative: true
                    onActiveFocusChanged: pop._tvFocus += activeFocus ? 1 : -1
                    onActivated: if (pop.devMode.length === 0) TvLink.pair(modelData.ip, modelData.name)
                    Keys.onDownPressed: {
                        if (index + 1 < tvRepeater.count) tvRepeater.itemAt(index + 1).forceActiveFocus()
                        else { var c = pop.standardButton(Dialog.Cancel); if (c) c.forceActiveFocus(Qt.TabFocus) }
                    }
                    Keys.onUpPressed: if (index > 0) tvRepeater.itemAt(index - 1).forceActiveFocus()
                }
            }
        }

        // ── Nothing found ─────────────────────────────────────────────────────
        Label {
            visible: pop.mode === "none"
            text: qsTr("No LG TV answered · turn it on, check it is on this network, and look again")
            font.family: Theme.family; font.pixelSize: Theme.pxBody; color: Theme.text
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
        }

        // ── Paired / failed ───────────────────────────────────────────────────
        ColumnLayout {
            visible: pop.mode === "done" || pop.mode === "failed"
            Layout.fillWidth: true
            spacing: pop._px(8)
            SuccessTick {
                Layout.alignment: Qt.AlignHCenter
                size: pop._px(30)
                visible: pop.mode === "done"
                onVisibleChanged: if (visible) play()
            }
            Label {
                text: pop.mode === "done"
                      ? (TvLink.input > 0 && TvLink.inputs.length >= TvLink.input
                         ? qsTr("Paired · this PC is on HDMI %1 (%2)").arg(TvLink.input).arg(TvLink.inputs[TvLink.input - 1])
                         : qsTr("Paired · pick this PC's input below"))
                      : (pop.devMode === "failed" || TvLink.pairError === "denied on the TV" ? qsTr("The TV said no") : TvLink.pairError)
                font.family: Theme.family; font.pixelSize: Theme.pxBody
                color: pop.mode === "done" ? Theme.inkText : Theme.danger
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
        }
    }
}
