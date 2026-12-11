import QtQuick 2.15
import QtQuick.Effects

import Theme 1.0

/*
 * ── A panel of glass (9.0.0, "Smerigliato") ──────────────────────────────────────────────────
 *
 * The dock, a card of Settings, a popup's slab: a GlassFill with the panel's tint, a shadow when
 * it floats, and since 25/11/2026 the 8.8.4 hairline (Theme.line) — the §9.6 rule 3 of
 * «no border» is withdrawn. The only lines are the accent's — `hot` (the focus: tint 14 % + the neon tube,
 * FocusGlow, since 25/11/2026) and `selected` (tint 16 %).
 *
 *   onPicture — it stands on a picture (Home's own image, a game's wallpaper): the dark glass in
 *               both themes (§9.6 rule 1).
 *   popup     — a popup's slab: fuller (glassPopupAlpha*).
 *
 * Children go on top of the glass, as in any Item. Flat since 25/11/2026: see GlassFill.
 */
Item {
    id: panel

    property real radius: Math.round(Theme.glassRadius * Theme.uiScale)
    property bool selected: false
    property bool hot: false
    property bool onPicture: false
    property bool popup: false
    property bool shadow: true
    // The slab's alpha when the instance decides it (LastraBackground over the blurred page, 03/12/2026);
    // negative = the theme's for the kind of panel.
    property real alphaOverride: -1
    // The shadow's shape (9.0.0): the long soft one of a panel standing alone. Since 26/11/2026
    // only what floats has one (popups, Home's dock): the cards and tiles of a page are flat.
    property real shadowOffset: Math.round(16 * Theme.uiScale)
    property real shadowBlur: Math.round(48 * Theme.uiScale)
    property real shadowSpread: -Math.round(8 * Theme.uiScale)

    RectangularShadow {
        anchors.fill: parent
        visible: panel.shadow
        radius: panel.radius
        offset.y: panel.shadowOffset
        blur: panel.shadowBlur
        spread: panel.shadowSpread
        color: Qt.rgba(0, 0, 0, panel.onPicture ? 0.40 : Theme.glassShadowAlpha)
    }

    GlassFill {
        anchors.fill: parent
        radius: panel.radius
        tint: panel.onPicture ? Theme.stageGlassTint : Theme.glassTint
        alpha: panel.alphaOverride >= 0 ? panel.alphaOverride
             : panel.popup ? (panel.onPicture ? Theme.stageGlassPopupAlpha : Theme.glassPopupAlpha)
                           : (panel.onPicture ? Theme.stageGlassAlpha : Theme.glassAlpha)
    }

    /*
     * The 8.8.4 hairline (25/11/2026, Marcello: «rimetti il bordino ovunque, non è male così»):
     * the panels' is the fainter Theme.line, the controls' (ReliefFill) Theme.lineHigh, as the cards
     * and the buttons of 8.8.4 had them. Not under the focus, which draws its own (FocusGlow).
     * ⚠️ Supersedes «no grey border around the elements» of 22/11/2026.
     */
    Rectangle {
        anchors.fill: parent
        radius: panel.radius
        visible: !panel.hot
        color: "transparent"
        border.width: 1
        border.color: panel.onPicture ? Theme.stageLine : Theme.line
    }

    // Selected / focused: the accent as a tint over the glass.
    Rectangle {
        anchors.fill: parent
        radius: panel.radius
        visible: panel.selected || panel.hot
        color: Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, panel.hot ? 0.14 : 0.16)
    }
    FocusGlow {
        anchors.fill: parent
        visible: panel.hot
        radius: panel.radius
        onPicture: panel.onPicture
    }
}
