import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5

// The app's one button (G8 D1 of docs/grammatica-ui.md, 9.0.0): neutral, 40 high, or 56 with
// `big` for a page's main action. The accent is the focus and nothing else (G4): a tint and the
// detached ring. Emits activated() on click / Return / Enter / Space.
Button {
    id: btn
    // The page's main action (Play, the Home dock): 56 instead of 40.
    property bool big: false
    // ⚠️ Kept so existing call sites still compile, but no longer drawn (G4 D6: the accent only
    // for states — the verb is told apart by the focus, not by its colour).
    property bool affirmative: false
    // Destructive action: the word in red (G4 D7: meaning in text and dots). The focus stays the
    // accent ring — there is one ring in the app.
    property bool danger: false
    // ⚠️ Unused since the grammar: the label is Theme.pxBody (pxTitle when big). Kept for callers.
    property int fontSize: 15
    // What A does, for the status bar, where the label is a value and not a verb (9.5.0).
    property string prompt: ""
    signal activated()

    // ⚠️ Do not set width/height on an instance of this. Two dialogs used to (108 and 190),
    // which both defeated the shared size and pinned them to fixed pixels while everything
    // around them scaled. If a dialog needs a wider button, widen it here for all of them.
    readonly property real _u: Theme.uiScale
    readonly property real _k: Theme.k

    activeFocusOnTab: true
    onClicked: btn.activated()
    Keys.onReturnPressed: { press.kick(); btn.activated() }
    Keys.onEnterPressed:  { press.kick(); btn.activated() }
    Keys.onSpacePressed:  { press.kick(); btn.activated() }

    // The press dips the button to 0.96 (G3 D4). The focus does not grow it: it jumps (G1).
    PressBounce { id: press; down: btn.down }

    HoverState { id: hov }

    background: Item {
        // 40 or 56 high (G8), at least 120 / 160 wide, and the label plus 24 / 32 each side.
        implicitWidth: Math.max(Math.round((btn.big ? 160 : 120) * btn._k),
                                btn.contentItem.implicitWidth + Math.round((btn.big ? 64 : 48) * btn._k))
        implicitHeight: Math.round((btn.big ? 56 : 40) * btn._k)
        readonly property real radius: Math.round(8 * btn._k)      // G8 D5: controls
        // Disabled: 0.4 everywhere (G4 D5); the reason is written by the caller, next to it.
        opacity: btn.enabled ? 1.0 : 0.4

        ReliefFill {
            anchors.fill: parent
            radius: parent.radius
            u: btn._u
            hot: btn.enabled && hov.keyFocused
            hue: Theme.accentFill
            hovered: hov.active
        }

        Behavior on scale {
            enabled: !Theme.reduceAnimations
            NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
        }
        scale: press.scale
    }
    contentItem: Label {
        text: btn.text
        color: !btn.enabled ? Theme.offline
             : btn.danger   ? Theme.danger
             :                Theme.text
        font.family: Theme.family
        font.pixelSize: btn.big ? Theme.pxTitle : Theme.pxBody
        font.weight: Font.Medium                                       // G5 D7: no Bold
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
