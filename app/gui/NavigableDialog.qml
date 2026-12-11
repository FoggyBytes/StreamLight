import Theme 1.0
import QtQuick 2.0
import QtQuick.Controls 2.5

Dialog {
    id: navDialog

    // 7.0.0: the shared spring in and quick out (PopEnter/PopExit), off with Reduce animations.
    enter: PopEnter {}
    exit: PopExit {}

    modal: true
    anchors.centerIn: Overlay.overlay

    // S9 (01/12/2026): how far the dialog stands above the middle — set by an on-screen keyboard
    // opening under it (VirtualKeyboard.liftDialog), back to 0 when the keyboard closes. While it is
    // lifted the dialog is placed by x / y instead of being anchored to the middle.
    property real lift: 0
    // Bound, not computed once: at aboutToShow the dialog has not its final size yet, and a
    // position worked out then was off once it grew (01/12/2026).
    function _placeLifted() {
        x = Qt.binding(function() {
            var o = Overlay.overlay
            return (o && parent) ? Math.round(parent.mapFromItem(o, (o.width - width) / 2, 0).x) : 0
        })
        y = Qt.binding(function() {
            var o = Overlay.overlay
            return (o && parent) ? Math.round(parent.mapFromItem(o, 0, (o.height - height) / 2).y - lift) : 0
        })
    }
    onLiftChanged: {
        if (lift > 0) { anchors.centerIn = undefined; _placeLifted() }
        else anchors.centerIn = Overlay.overlay
    }
    Behavior on y { enabled: !Theme.reduceAnimations && navDialog.lift > 0 && navDialog.keyboard === null; NumberAnimation { duration: Theme.motionBase; easing.type: Easing.OutCubic } }

    // A dialog with a field for the on-screen keyboard opens already where it will stand with the
    // keyboard up, so nothing moves when the keyboard appears (Marcello, 01/12/2026).
    property var keyboard: null
    function _liftFor(k) {
        var o = Overlay.overlay
        if (!o || !k) return 0
        return Math.max(0, (o.height + height) / 2 + Math.round(24 * Theme.k) - k._baseY)
    }

    // Theme.scrim over the page, like every dialog opened on one (6.3.1, §80.9). This used to
    // be `Item {}` — no dim at all — so a confirmation or an error sat on a fully lit page while
    // Power, Update and Options darkened theirs. The rule now (option A, chosen by Marcello on
    // 24/09/2026): a scrim when a dialog opens on a page; none on the small editors that open
    // over another dialog or over Settings — the profile name, the custom resolution and frame
    // rate, the rebinding dialogs — so nothing is ever darkened twice. Every message and
    // confirmation built on this opens on a page.
    // 9.0.0 «Lastra» (plan phase 2): the page behind blurred and darkened — see LastraScrim.
    Overlay.modal: LastraScrim { }
    Overlay.modeless: Item {}

    // When true the affirmative button (Ok / Yes) is rendered in danger red
    // instead of accent green. Inherited by NavigableMessageDialog.
    property bool affirmativeIsDanger: false

    // Help URL opened when DialogButtonBox emits helpRequested (Dialog.Help in
    // standardButtons). Empty by default; subclasses or call sites set it.
    property string helpUrl: ""

    // The window scale every other dialog is drawn at (6.3.1). This one — and with it every
    // error and confirmation in the app, which are all built on it — was still in fixed
    // pixels, so on a large screen it opened visibly smaller than the page behind it.
    // Hairlines stay 1 px, as everywhere else.
    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }

    padding: _px(32)

    // The words on the buttons (26/11/2026, plan §10.6 popup B): the action's own verb on the
    // affirmative one («Delete», «Quit», «Restart now»), never Yes; the dismissive one always
    // «Cancel», never No.
    property string acceptText: ""
    property string rejectText: ""
    // The word on a third, Discard-role button (S19, 03/12/2026: «Skip this version»).
    property string discardText: ""
    // G1 D6.1 (docs/grammatica-ui.md): a popup closes with B and with a click outside, unless
    // something is half-done in it (a name being typed, a test running) — then B only.
    property bool holdOnOutsideClick: false
    closePolicy: holdOnOutsideClick ? Popup.CloseOnEscape : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)

    // 9.0.0: a slab of frosted glass, no border (LastraBackground). It was Theme.card under a line.
    background: LastraBackground {}

    footer: DialogButtonBox {
        id: dialogButtonBox
        standardButtons: navDialog.standardButtons
        // No buttons, no footer (S28, 04/12/2026: the keypad of the custom popups takes their
        // place) — its paddings alone left an empty band under the content.
        visible: navDialog.standardButtons !== Dialog.NoButton
        // Affirmative (Yes / OK) on the LEFT, dismissive (No / Cancel) on the RIGHT,
        // to match StreamTweak's dialogs. The Qt default here is the opposite order.
        buttonLayout: DialogButtonBox.WinLayout
        alignment: Qt.AlignHCenter
        spacing: navDialog._px(14)
        topPadding: navDialog._px(8)
        // 25/11/2026: the footer sits outside the dialog's padding, so without its own the
        // buttons stood a few pixels from the slab's bottom edge (Host details, every message).
        bottomPadding: navDialog._px(28)
        // The sides too (S19, 03/12/2026): three buttons wider than the content stood against the
        // slab's edges (the update prompt).
        leftPadding: navDialog._px(28)
        rightPadding: navDialog._px(28)
        background: Rectangle { color: "transparent" }

        // Not DialogButton, although it draws the same thing: DialogButtonBox answers the
        // buttons' clicked(), and DialogButton turns Return into activated() instead.
        delegate: Button {
            id: btn
            readonly property int role: DialogButtonBox.buttonRole
            // ApplyRole too (S15, 03/12/2026): an action that keeps the dialog open — Add a host
            // searches inside it — takes the verb in acceptText like Ok does.
            readonly property bool isAffirmative: role === DialogButtonBox.AcceptRole
                                                  || role === DialogButtonBox.YesRole
                                                  || role === DialogButtonBox.ApplyRole
            readonly property bool isDanger: isAffirmative && navDialog.affirmativeIsDanger
            // A notice with nothing to choose: its one button says Close (G7 D2), never OK.
            readonly property bool isLoneOk: isAffirmative && navDialog.acceptText.length === 0
                                             && (navDialog.standardButtons & (Dialog.Cancel | Dialog.No)) === 0
                                             && (navDialog.standardButtons & (Dialog.Ok | Dialog.Close)) !== 0

            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed:  clicked()
            // For the status bar's A (barHints): the button under the focus and its word.
            onActiveFocusChanged: if (activeFocus) { navDialog._focusedBtn = btn; navDialog._focusedLabel = contentItem.text }
            // Up from the buttons: to the content, when the instance says where (buttonsUp).
            Keys.onUpPressed: navDialog.buttonsUp()
            // Left and right: the button beside it ON SCREEN (11/12/2026). The focus chain follows the
            // order the buttons were made in, not the layout: in Update host (MacLayout) right from
            // Install never reached Cancel. At the last button the cursor stays.
            Keys.onRightPressed: { var n = navDialog._besideButton(btn, 1);  if (n) n.forceActiveFocus(Qt.TabFocus) }
            Keys.onLeftPressed:  { var n = navDialog._besideButton(btn, -1); if (n) n.forceActiveFocus(Qt.TabFocus) }

            // The accent (or red for a danger action) is reserved for FOCUS; the affirmative role
            // is shown by its text colour. 9.0.0 «Rilievo», as DialogButton: flat frosted glass, no
            // shadow, no grey border; focused, the hue as a tint and the neon tube (FocusGlow).
            // The app's one button (G8 D1): 40 high, at least 120 wide, radius 8, neutral; the
            // accent is the focus alone (G4 D6).
            background: Item {
                implicitWidth: Math.max(Math.round(120 * Theme.k), btn.contentItem.implicitWidth + Math.round(48 * Theme.k))
                implicitHeight: Math.round(40 * Theme.k)
                ReliefFill {
                    anchors.fill: parent
                    radius: Math.round(8 * Theme.k)
                    u: navDialog._u
                    hot: btn.activeFocus
                    hue: Theme.accentFill
                    hovered: btn.hovered
                }
            }
            contentItem: Label {
                text: btn.isAffirmative && navDialog.acceptText.length > 0 ? navDialog.acceptText
                    : btn.role === DialogButtonBox.DestructiveRole && navDialog.discardText.length > 0 ? navDialog.discardText
                    : btn.role === DialogButtonBox.NoRole || (btn.role === DialogButtonBox.RejectRole && navDialog.rejectText.length > 0)
                      ? (navDialog.rejectText.length > 0 ? navDialog.rejectText : qsTr("Cancel"))
                      : btn.isLoneOk ? qsTr("Close")
                      : btn.text
                // The word in red for a destructive verb (G4 D7: meaning in text); otherwise neutral.
                color: btn.isDanger ? Theme.danger : Theme.text
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                font.weight: Font.Medium
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        onHelpRequested: {
            if (navDialog.helpUrl) {
                Qt.openUrlExternally(navDialog.helpUrl)
            }
            close()
        }
    }

    /*
     * The focus goes back to where it was when the dialog opened (8.0.0), and only failing that
     * to the stack. It used to go to the stack always: a confirmation opened over another popup
     * (Remove profile in Host profiles) handed the focus to the page BEHIND that popup, and the
     * D-pad drove Home while the profile dialog stayed on screen — B on the page went back, or
     * offered to quit.
     *
     * Connections and not onAboutToShow / onClosed: an instance that writes its own onClosed
     * (HomeScreen's dialogs, the profile confirmation) replaces a handler declared here, and
     * the restore must run for every one of them. A beat later (callLater), after Qt's own
     * focus hand-over at the end of the exit.
     */
    property Item _focusBefore: null
    // False for an instance that places the focus itself on closing (the profile confirmation:
    // the chip the focus came from may have just been removed).
    property bool restoreFocus: true

    // The status bar while the dialog is open (G1 D6.2, S8 01/12/2026): A with the focused
    // button's word, B the way out. Set `appShell` on an instance to have it — each popup's step
    // in the series turns it on; without it the bar is left alone, as before.
    property var appShell: null
    // A on the status bar's field prompt (fieldHint), for a click on it: the instance opens its keyboard.
    signal fieldActivated()
    // The D-pad's up on a footer button (S18, 03/12/2026): the instance moves the focus back into
    // its content — Update host to the scope selector, Add a host to the field.
    signal buttonsUp()
    // The footer's button `step` places from `btn` as they stand on screen (-1 left, 1 right), or null.
    function _besideButton(btn, step) {
        var box = navDialog.footer
        if (!box || !box.contentChildren) return null
        var row = []
        for (var i = 0; i < box.contentChildren.length; i++) {
            var b = box.contentChildren[i]
            if (b && b.visible && b.enabled) row.push(b)
        }
        row.sort(function(a, b) { return a.mapToItem(null, 0, 0).x - b.mapToItem(null, 0, 0).x })
        var j = row.indexOf(btn) + step
        return row.indexOf(btn) >= 0 && j >= 0 && j < row.length ? row[j] : null
    }
    property Item _focusedBtn: null
    property string _focusedLabel: ""
    readonly property bool _hasReject: (standardButtons & (Dialog.Cancel | Dialog.No)) !== 0
    // What A does when the focus is NOT on a button (a field: «Edit», which opens the on-screen
    // keyboard) — set by the instance; empty = A is not printed there.
    property string fieldHint: ""
    readonly property bool _onButton: _focusedBtn !== null && _focusedBtn.activeFocus
    // A popup whose keys are its own (S28: the number keypad inside Custom resolution / frame rate)
    // gives the whole bar here; barAction then hands the prompt's kind back through hintAction.
    property var hintsOverride: null
    signal hintAction(string kind)
    readonly property var barHints: {
        if (hintsOverride) return hintsOverride
        var h = []
        if (_onButton && _focusedLabel.length > 0) h.push({ btn: "A", key: "Enter", act: _focusedLabel, kind: "a" })
        else if (!_onButton && fieldHint.length > 0) h.push({ btn: "A", key: "Enter", act: fieldHint, kind: "field" })
        h.push({ btn: "B", key: "Esc",
                 act: _hasReject ? (rejectText.length > 0 ? rejectText : qsTr("Cancel")) : qsTr("Close"),
                 kind: "b" })
        return h
    }
    function barAction(kind) {
        if (hintsOverride) { navDialog.hintAction(kind); return }
        if (kind === "a") { if (_focusedBtn) _focusedBtn.clicked() }
        else if (kind === "field") navDialog.fieldActivated()
        else if (kind === "b") { if (_hasReject) navDialog.reject(); else navDialog.close() }
    }

    Connections {
        target: navDialog
        function onAboutToShow() {
            navDialog._focusBefore = (typeof window !== "undefined" && window) ? window.activeFocusItem : null
            if (navDialog.keyboard) navDialog.lift = Qt.binding(function() { return navDialog._liftFor(navDialog.keyboard) })
        }
        function onOpened() { if (navDialog.appShell) navDialog.appShell.takeOverBar(navDialog) }
        function onAboutToHide() { if (navDialog.appShell) navDialog.appShell.releaseBar(navDialog) }
        function onClosed() {
            if (!navDialog.restoreFocus) return
            var f = navDialog._focusBefore
            navDialog._focusBefore = null
            Qt.callLater(function() {
                if (f && f.visible && f.enabled) f.forceActiveFocus()
                else if (typeof stackView !== "undefined" && stackView) stackView.forceActiveFocus()
            })
        }
    }
}
