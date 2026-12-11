import QtQuick 2.15

import Theme 1.0

/*
 * ── «Rilievo»: the body of a button, a chip, a selector (9.0.0) ─────────────────────────────
 *
 * ⚠️ Since 25/11/2026 the 8.8.4 recipe again (Marcello): a wash of the reading colour at 8 % and a
 * hairline — no glass of its own, no gradient, no shadow (the «Rilievo» of 23/11 had frosted glass,
 * a veil and a short shadow). Put it as the first child of the control, filling it — EVERY button,
 * chip, selector and text field of the app is drawn by this (PillButton, DialogButton,
 * SegmentedSelector and the dialogs' own Buttons and fields).
 *
 *   hot      — the focus: the hue as a tint (14 %) and the neon tube (FocusGlow, «Tubo»).
 *   hue      — the focus colour: the accent, or Theme.danger for a destructive button.
 *   selected — the chosen one of several (a chip, a choice): the accent at 18 % under its 55 %
 *              line (§9.6 rule 3).
 *   lit      — a lit control (an accented chip): that colour as a tint (22 %) and a 2 px line.
 *   hovered  — under the pointer: the wash at 15 %.
 *   onPicture— standing on a picture: a white wash in both themes (§9.6 rule 1).
 */
Item {
    id: rf

    property real  radius: 0
    property bool  hot: false
    property color hue: Theme.accentFill
    property color lit: "transparent"
    property bool  hovered: false
    property bool  onPicture: false
    property bool  selected: false
    property real  u: Theme.uiScale

    readonly property bool _lit: lit.a > 0
    // The reading colour: white on a picture (and in Dark), the theme's ink in Light.
    readonly property color _wash: onPicture ? Qt.rgba(1, 1, 1, 1) : Theme.tintBase

    /*
     * ⚠️ 25/11/2026 (Marcello: «adatta lo stile a quello della 8.8.4… solo trasparenza»): the
     * 8.8.4 button again — a wash of the reading colour, 8 % (15 % under the pointer), over
     * whatever the control stands on, and a hairline at rest. No glass of its own any more: a
     * control used to show the blurred page behind its panel, which on a light veil reads as a
     * hole cut through the panel. The panels keep the blur; the controls are transparent on them.
     * The hairline is the 8.8.4 one, here only — the large panels stay without a border.
     */
    Rectangle {
        anchors.fill: parent
        radius: rf.radius
        color: Qt.rgba(rf._wash.r, rf._wash.g, rf._wash.b, rf.hovered ? 0.15 : (rf.onPicture ? 0.10 : 0.08))
        border.width: rf.hot || rf.selected || rf._lit ? 0 : 1
        border.color: rf.onPicture ? Theme.stageLineHigh : Theme.lineHigh
        Behavior on color {
            enabled: !Theme.reduceAnimations
            ColorAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
        }
    }

    // Selected: the accent at 18 % under its 55 % line.
    Rectangle {
        anchors.fill: parent
        radius: rf.radius
        readonly property color c: rf.onPicture ? Theme.accent : Theme.accentFill
        visible: rf.selected && !rf.hot && !rf._lit
        // Selected: the accent tint at 18 %, no edge (G4 D2) — the edge is the focus ring's alone.
        color: Qt.rgba(c.r, c.g, c.b, 0.18)
        border.width: 0
        border.color: Qt.rgba(c.r, c.g, c.b, 0.55)
    }
    // Lit (a caller's colour): a tint of it and a 2 px line of it.
    Rectangle {
        anchors.fill: parent
        radius: rf.radius
        visible: rf._lit && !rf.hot
        color: Qt.rgba(rf.lit.r, rf.lit.g, rf.lit.b, 0.22)
        border.width: 2
        border.color: rf.lit
    }
    // Focused: the hue as a tint and the tube.
    Rectangle {
        anchors.fill: parent
        radius: rf.radius
        visible: rf.hot
        color: Qt.rgba(rf.hue.r, rf.hue.g, rf.hue.b, 0.14)
    }
    FocusGlow {
        anchors.fill: parent
        visible: rf.hot
        radius: rf.radius
        hue: rf.hue
        onPicture: rf.onPicture
        u: rf.u
    }
}
