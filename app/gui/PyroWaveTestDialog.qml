import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import PyroWaveTest 1.0
import ComputerManager 1.0

// PyroWave Test (7.0.0), opened from the host's Options. Two steps — the wired network to the
// host, then this device's decoder — and a bitrate for the chosen target, which "Use" writes
// where the host's bitrate lives (its active profile when that sets one, else Settings).
// The pace the test finds is kept for the host and announced by every later PyroWave stream to
// it; that part needs no button.
//
// The target is chosen BEFORE the test, as in Nonary's calibrator: the frame-shaped probe sends
// frames as large as the target implies, so the pace it finds belongs to that target. Moving
// the target after a result turns the popup back into "Start" for the new one.
//
// Pad: ◀ ▶ target (on the selector) · ▲ ▼ between the selector and the buttons · A the focused
// button · X Test again · B Cancel / Close. Keyboard: arrows, Enter, R, Esc.
//
// 9.0.0 (25/11/2026, Marcello: «non è coerente con il resto»): built like Power — the targets are
// a SegmentedSelector (they were hand-drawn boxes with a grey line), the buttons take the focus and
// show it (the one to press used to sit in white relief while the keys went elsewhere), and the
// little row of prompts under them is gone, as in every other Lastra.
Popup {
    id: dlg

    property string hostUuid: ""
    property string hostName: ""
    // Set by HomeScreen: shows the "bitrate set" notice once the popup has closed.
    property var notify: null

    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }

    transformOrigin: Popup.Center
    enter: PopEnter {}
    exit: PopExit {}
    modal: true
    Overlay.modal: LastraScrim { }
    focus: true
    anchors.centerIn: Overlay.overlay
    closePolicy: Popup.CloseOnPressOutside
    padding: dlg._px(32)
    width: dlg._px(760)

    background: LastraBackground {}

    // ── state ────────────────────────────────────────────────────────────────────────────────
    property int _target: 1
    property var _settings: ({})
    readonly property int _phase: PyroWaveTest.hostUuid === dlg.hostUuid ? PyroWaveTest.phase : 0
    readonly property var _result: PyroWaveTest.result
    readonly property bool _running: _phase === 1 || _phase === 2
    // A result for another target than the one now selected is not an answer: offer Start.
    readonly property bool _done: _phase === 3 && _result.target === _target
    readonly property bool _idle: !_running && !_done

    readonly property var _targets: [
        { name: qsTr("Minimum"),     what: qsTr("Half of Recommended: the lowest bitrate that still looks clean") },
        { name: qsTr("Recommended"), what: qsTr("A good image, the PyroWave author's 35 dB") },
        { name: qsTr("Moderate"),    what: qsTr("60% of the slower link, room for everything else on the network") },
        { name: qsTr("Maximum"),     what: qsTr("All the network carries without loss, within this device's reach") }
    ]

    function _start() {
        PyroWaveTest.start(ComputerManager, dlg.hostUuid, dlg._target)
    }
    function _use() {
        var where = PyroWaveTest.applyBitrate(dlg.hostUuid, dlg._result.bitrateKbps)
        var text = qsTr("Video bitrate set to %1 Mbps %2").arg(Math.round(dlg._result.bitrateKbps / 1000)).arg(where)
        dlg.close()
        if (dlg.notify) dlg.notify(text)
    }
    function _back() {
        if (dlg._running) PyroWaveTest.cancel()
        else dlg.close()
    }

    onAboutToShow: {
        PyroWaveTest.show(dlg.hostUuid)
        dlg._settings = PyroWaveTest.settingsFor(dlg.hostUuid)
        var saved = PyroWaveTest.savedResult(dlg.hostUuid)
        dlg._target = saved.target !== undefined ? saved.target : 1
    }
    onOpened: {
        dlg._focusPrimary()
        if (appShell) appShell.takeOverBar(dlg)
    }
    onClosed: if (dlg._running) PyroWaveTest.cancel()

    // The button that answers A in this state: Start / Try again, Cancel, Use (or Test again when
    // PyroWave is not this host's codec). The focus follows the state, so A always means it.
    readonly property Item _primary: dlg._idle ? startBtn : dlg._running ? cancelBtn
                                   : (dlg._settings.pyroWave === true ? useBtn : againBtn)
    function _focusPrimary() { if (dlg.opened) Qt.callLater(function() { dlg._primary.forceActiveFocus() }) }
    on_PrimaryChanged: {
        // Only when the focus was on the buttons (or nowhere): never pulled off the selector —
        // except when a test starts, which greys the selector out and leaves Cancel to press.
        if (!targetSel.activeFocus || dlg._running) _focusPrimary()
    }
    // ◀ ▶ along the visible buttons; ▲ to the selector.
    function _buttons() {
        var b = [], all = [startBtn, closeBtn, cancelBtn, useBtn, againBtn]
        for (var i = 0; i < all.length; i++) if (all[i].visible) b.push(all[i])
        return b
    }
    function _stepButton(from, d) {
        var b = _buttons(), i = b.indexOf(from)
        if (i >= 0 && i + d >= 0 && i + d < b.length) b[i + d].forceActiveFocus()
    }

    // The status bar while the test is open (G1 D6.2): A with the focused button's word (on the
    // targets ◀ ▶ choose and A is not printed), X Test again after a result, B the way out.
    property var appShell: null
    property Item _focusedBtn: null
    readonly property var barHints: {
        var h = []
        var b = dlg._focusedBtn
        if (b && b.activeFocus && b.visible) h.push({ btn: "A", key: "Enter", act: b.text, kind: "a" })
        if (dlg._done) h.push({ btn: "X", key: "R", act: qsTr("Test again"), kind: "again" })
        h.push({ btn: "B", key: "Esc", act: dlg._running ? qsTr("Cancel") : dlg._idle ? qsTr("Cancel") : qsTr("Close"), kind: "b" })
        return h
    }
    function barAction(kind) {
        if (kind === "a") { if (dlg._focusedBtn) dlg._focusedBtn.activated() }
        else if (kind === "again") dlg._start()
        else if (kind === "b") dlg._back()
    }
    onAboutToHide: if (appShell) appShell.releaseBar(dlg)

    // ── pieces ───────────────────────────────────────────────────────────────────────────────
    component Line: Label {
        width: parent ? parent.width : implicitWidth
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        font.family: Theme.family
        font.pixelSize: Theme.pxSmall
        color: Theme.text2
    }

    // One step, drawn as Wake's (S11, Marcello 02/12/2026): a glyph — the tick when done, the
    // spinner while it runs, nothing before —, the name, what it found on the right; the progress
    // bar only under the step that is running. The row keeps its height either way.
    component StepRow: Item {
        id: step
        property string name: ""
        property string status: ""
        property real p: 0
        property bool active: false
        property bool done: false
        width: parent ? parent.width : 0
        height: dlg._px(50)

        Item {
            id: glyph
            width: dlg._px(26); height: dlg._px(26)
            y: dlg._px(4)
            SuccessTick {
                anchors.centerIn: parent
                size: dlg._px(18)
                visible: step.done
                onVisibleChanged: if (visible) play()
                Component.onCompleted: if (visible) play()
            }
            Spinner {
                anchors.centerIn: parent
                bodySize: dlg._px(15)
                visible: step.active
                running: visible
            }
        }
        Label {
            id: stepName
            anchors.left: glyph.right; anchors.leftMargin: dlg._px(10)
            anchors.verticalCenter: glyph.verticalCenter
            text: step.name
            font.family: Theme.family; font.pixelSize: Theme.pxBody
            color: step.active || step.done ? Theme.text : Theme.text3
        }
        Label {
            anchors.right: parent.right
            anchors.left: stepName.right; anchors.leftMargin: dlg._px(16)
            anchors.verticalCenter: glyph.verticalCenter
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideLeft
            text: step.status
            font.family: Theme.family; font.pixelSize: Theme.pxSmall
            color: step.active ? Theme.text : step.done ? Theme.text2 : Theme.text3
        }
        Rectangle {
            visible: step.active
            anchors.left: stepName.left; anchors.right: parent.right
            y: glyph.y + glyph.height + dlg._px(8)
            height: dlg._px(4); radius: height / 2
            color: Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.10)
            Rectangle {
                height: parent.height; radius: parent.radius
                width: parent.width * Math.max(0.02, step.p)
                color: Theme.accentFill
                Behavior on width { enabled: !Theme.reduceAnimations; NumberAnimation { duration: Theme.motionSlow; easing.type: Easing.OutCubic } }
            }
        }
    }

    // ── content ──────────────────────────────────────────────────────────────────────────────
    contentItem: FocusScope {
        id: keys
        focus: true
        implicitHeight: body.implicitHeight

        // What the focused selector or button did not take.
        Keys.onPressed: function(event) {
            var k = event.key
            if (k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Space) {
                if (dlg._done && dlg._settings.pyroWave) dlg._use()
                else if (dlg._idle) dlg._start()
            } else if (k === Qt.Key_Menu || k === Qt.Key_R) {
                if (dlg._done) dlg._start()
            } else if (k === Qt.Key_Escape || k === Qt.Key_Back) {
                dlg._back()
            } else {
                return
            }
            event.accepted = true
        }

        Column {
            id: body
            width: parent.width
            spacing: dlg._px(16)

            Column {
                width: parent.width
                spacing: dlg._px(6)
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    // Action and host (S11, Marcello 02/12/2026).
                    textFormat: Text.PlainText
                    text: dlg.hostName.length ? qsTr("Test PyroWave on %1").arg(dlg.hostName) : qsTr("Test PyroWave")
                    font.family: Theme.family; font.pixelSize: Theme.pxH2; font.weight: Font.DemiBold
                    color: Theme.text
                }
                Line {
                    text: dlg._idle && dlg._phase !== 4
                          ? qsTr("The wired network to the host, then this device's decoder · about a minute")
                          : qsTr("For %1 · now %2 Mbps").arg(dlg._settings.format || "").arg(Math.round((dlg._settings.bitrateKbps || 0) / 1000))
                }
            }

            // The targets, chosen before the test.
            SegmentedSelector {
                id: targetSel
                anchors.horizontalCenter: parent.horizontalCenter
                labels: dlg._targets.map(function(t) { return t.name })
                currentIndex: dlg._target
                enabled: !dlg._running
                onActivated: function(i) { dlg._target = i }
                Keys.onDownPressed: function(event) { dlg._primary.forceActiveFocus(); event.accepted = true }
                Keys.onUpPressed: function(event) { event.accepted = true }
            }
            Line { text: dlg._targets[dlg._target].what; color: Theme.text3 }

            StepRow {
                name: qsTr("Network")
                active: dlg._phase === 1; done: dlg._done || dlg._phase === 2
                p: dlg._phase === 1 ? PyroWaveTest.progress : 0
                status: dlg._phase === 1 ? PyroWaveTest.status
                      : dlg._done ? qsTr("up to %1 Mbps").arg(dlg._result.budgetMbps)
                                    + (dlg._result.paceMbps > 0 ? qsTr(" · frames at %1 Mbps").arg(dlg._result.paceMbps) : "")
                      : qsTr("this device ↔ %1, wired").arg(dlg.hostName)
            }
            StepRow {
                name: qsTr("Decoder")
                active: dlg._phase === 2; done: dlg._done
                p: dlg._phase === 2 ? PyroWaveTest.progress : 0
                status: dlg._phase === 2 ? PyroWaveTest.status
                      : dlg._done ? qsTr("%1 ms per frame").arg(dlg._result.frameMs)
                      : qsTr("this device's GPU")
            }

            // ── the answer ──
            Column {
                visible: dlg._done
                width: parent.width
                spacing: dlg._px(8)
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    topPadding: dlg._px(6)
                    text: qsTr("%1 Mbps").arg(Math.round((dlg._result.bitrateKbps || 0) / 1000))
                    font.family: Theme.family; font.pixelSize: Theme.pxDisplay; font.bold: true
                    color: Theme.text
                }
                Line {
                    text: (dlg._result.quality === "full" ? qsTr("Good image") :
                           dlg._result.quality === "reduced" ? qsTr("Slightly soft image") : qsTr("Soft image"))
                          + qsTr(" · %1 dB").arg(dlg._result.qualityDb)
                          + (dlg._result.deviceLimited ? qsTr(" · lowered so this device keeps up") :
                             dlg._result.linkLimited ? qsTr(" · limited by the network") : "")
                }
                Line {
                    visible: dlg._result.keepsUp === false
                    text: qsTr("This device falls behind even at this bitrate: a lower resolution or frame rate will be smoother")
                    color: Theme.warning
                }
                Line {
                    visible: dlg._result.paceMbps > 0
                    text: qsTr("Every PyroWave stream to %1 now asks for its frames at %2 Mbps%3")
                          .arg(dlg.hostName).arg(dlg._result.paceMbps)
                          .arg(dlg._result.paceQualified ? "" : qsTr(", the best this network managed"))
                    font.pixelSize: Theme.pxCaption
                    color: Theme.text3
                }
                Line {
                    visible: dlg._settings.pyroWave === false
                    text: qsTr("PyroWave isn't the codec for this host: choose it in Settings → Video to use this")
                    color: Theme.warning
                }
                Line {
                    text: qsTr("Tested %1 · %2").arg(dlg._result.testedDay || "").arg(dlg._result.format || "")
                    font.pixelSize: Theme.pxCaption
                    color: Theme.text3
                }
            }

            Line {
                visible: dlg._phase === 4 && PyroWaveTest.error.length > 0
                text: PyroWaveTest.error
                color: Theme.danger
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: dlg._px(12)
                DialogButton {
                    id: startBtn
                    onActiveFocusChanged: if (activeFocus) dlg._focusedBtn = startBtn
                    visible: dlg._idle
                    affirmative: true
                    text: dlg._phase === 4 ? qsTr("Try again") : qsTr("Start")
                    onActivated: dlg._start()
                    Keys.onUpPressed: function(event) { targetSel.forceActiveFocus(); event.accepted = true }
                    Keys.onLeftPressed: function(event) { dlg._stepButton(startBtn, -1); event.accepted = true }
                    Keys.onRightPressed: function(event) { dlg._stepButton(startBtn, 1); event.accepted = true }
                }
                // At rest the verb and Cancel, as every dialog (S11, Marcello 02/12/2026).
                DialogButton {
                    id: closeBtn
                    onActiveFocusChanged: if (activeFocus) dlg._focusedBtn = closeBtn
                    visible: dlg._idle
                    text: qsTr("Cancel")
                    onActivated: dlg.close()
                    Keys.onUpPressed: function(event) { targetSel.forceActiveFocus(); event.accepted = true }
                    Keys.onLeftPressed: function(event) { dlg._stepButton(closeBtn, -1); event.accepted = true }
                    Keys.onRightPressed: function(event) { dlg._stepButton(closeBtn, 1); event.accepted = true }
                }
                DialogButton {
                    id: cancelBtn
                    onActiveFocusChanged: if (activeFocus) dlg._focusedBtn = cancelBtn
                    visible: dlg._running
                    text: qsTr("Cancel")
                    onActivated: PyroWaveTest.cancel()
                    Keys.onUpPressed: function(event) { event.accepted = true }
                    Keys.onLeftPressed: function(event) { event.accepted = true }
                    Keys.onRightPressed: function(event) { event.accepted = true }
                }
                DialogButton {
                    id: useBtn
                    onActiveFocusChanged: if (activeFocus) dlg._focusedBtn = useBtn
                    visible: dlg._done && dlg._settings.pyroWave === true
                    affirmative: true
                    text: qsTr("Use %1 Mbps").arg(Math.round((dlg._result.bitrateKbps || 0) / 1000))
                    onActivated: dlg._use()
                    Keys.onUpPressed: function(event) { targetSel.forceActiveFocus(); event.accepted = true }
                    Keys.onLeftPressed: function(event) { dlg._stepButton(useBtn, -1); event.accepted = true }
                    Keys.onRightPressed: function(event) { dlg._stepButton(useBtn, 1); event.accepted = true }
                }
                DialogButton {
                    id: againBtn
                    onActiveFocusChanged: if (activeFocus) dlg._focusedBtn = againBtn
                    visible: dlg._done
                    text: qsTr("Test again")
                    onActivated: dlg._start()
                    Keys.onUpPressed: function(event) { targetSel.forceActiveFocus(); event.accepted = true }
                    Keys.onLeftPressed: function(event) { dlg._stepButton(againBtn, -1); event.accepted = true }
                    Keys.onRightPressed: function(event) { dlg._stepButton(againBtn, 1); event.accepted = true }
                }
            }
        }
    }
}
