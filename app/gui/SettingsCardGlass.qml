import QtQuick 2.15

import Theme 1.0

/*
 * ── The glass of one card of Settings (9.0.0, plan phase 3, «A · Schede») ───────────────────
 *
 * Put inside a card (the Rectangle that holds a section's rows, made transparent): it fills the
 * card from under its rows, and — when the item just above the card in its column is the
 * section's title (an uppercase Label) — it reaches up to take the title in, so the title sits
 * at the top of the card of glass as in docs/mockups/vetro/SettingsVetroMockup.qml (Marcello,
 * 23/11/2026: «dentro la card»). The rows and the titles stay where they were; only the glass
 * is drawn around them, which is why 18 sections did not have to be rebuilt.
 *
 * Settings stands on Nebbia always, so this is the theme's glass (GlassPanel).
 *
 * Flat since 26/11/2026, as the cards of 8.8.4: no shadow under it.
 */
GlassPanel {
    id: cg

    property Item card: parent
    // Glass above the title's words.
    property real titlePad: Math.round(14 * Theme.uiScale)

    readonly property Item _title: {
        var col = card ? card.parent : null
        if (!col) return null
        var kids = col.children
        var prev = null
        for (var i = 0; i < kids.length; i++) {
            if (kids[i] === card) break
            if (kids[i].visible) prev = kids[i]
        }
        // S33 (04/12/2026): a title named «sectionTitle» (sentence case, G5 D6), or — on the tabs not reviewed
        // yet — an uppercase Label, as before.
        return (prev && prev.font !== undefined
                && (prev.objectName === "sectionTitle" || prev.font.capitalization === Font.AllUppercase)) ? prev : null
    }
    readonly property real _spacing: card && card.parent && card.parent.spacing !== undefined ? card.parent.spacing : 0

    z: -1
    anchors.fill: parent
    anchors.topMargin: _title ? -(_title.height - _title.topPadding + _spacing + titlePad) : 0
    radius: Math.round(18 * Theme.uiScale)
    // Flat, as the cards of 8.8.4 (26/11/2026, Marcello): its tint and hairline, no shadow under it.
    shadow: false
}
