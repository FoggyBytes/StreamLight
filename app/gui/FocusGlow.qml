import QtQuick

import Theme 1.0

/*
 * ── The focus (9.0.0) ─────────────────────────────────────────────────────────────────────────
 *
 * 26/11/2026, Marcello, alternative A of docs/mockups/vetro/EvoluzioneMockup.qml (topic 1): a
 * FLAT line of the accent standing a little away from the control, nothing blurred. It replaces
 * the «Tubo» of 25/11 (line + light core + glow): the last «volume» in a language gone back to the
 * flat tint and thin line of 8.8.4 — as big as the control on the small ones, a halo on the
 * covers, a smudge in Light, and a glow the views had to make room for. The file keeps its name so
 * the twenty places that draw a focus did not change.
 *
 * ONE drawing of the focus for the whole app: ReliefFill (buttons, chips, selectors, fields),
 * GlassPanel (cards, tiles, slabs) and every control that draws its own focus put this over
 * themselves, filling their shape. Only the line: the tint inside is the control's.
 *
 * `hue` the accent by default (its darker ink in Light, for 3:1 on the light surfaces),
 * Theme.danger for a destructive control; `onPicture` the stage's accent on a picture.
 */
Item {
    id: fg

    property real radius: 0
    property color hue: onPicture ? Theme.accent : (Theme.light ? Theme.ink : Theme.accentFill)
    property bool onPicture: false
    property real u: Theme.uiScale
    // On the item's own edge instead of outside it (S27, 04/12/2026): the rows of an anchored menu
    // stand 8 from the slab, and a ring drawn outside them ran onto the slab's edge and over the
    // hairline above Delete. Inset, the ring keeps the row's radius — concentric with the slab.
    property bool inset: false

    // The gap between the control and the line, and the line: 3 and 2 units of the 1330-wide
    // design — 4 and 3 px at 1920 x 1080.
    readonly property int _gap: Math.max(2, Math.round(3 * u))
    readonly property int _stroke: Math.max(2, Math.round(2 * u))

    Rectangle {
        anchors.fill: parent
        anchors.margins: fg.inset ? 0 : -(fg._gap + fg._stroke)
        radius: fg.inset ? fg.radius : (fg.radius > 0 ? fg.radius + fg._gap + fg._stroke : 0)
        color: "transparent"
        border.width: fg._stroke
        border.color: fg.hue
        antialiasing: true
    }
}
