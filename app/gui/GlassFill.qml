import QtQuick 2.15

import Theme 1.0

/*
 * ── The fill of a glass surface (9.0.0) ──────────────────────────────────────────────────────
 *
 * One flat tint at an alpha, over whatever is behind it — the cards of 8.8.4. (Reduce
 * transparency, and the solid colour it drew, went in G9 of docs/grammatica-ui.md.)
 *
 * ⚠️ It used to look through a blurred capture of the page (GlassSource) and add a grain. The blur
 * went on 25/11/2026 (Marcello: «applica trasparenza senza sfocatura anche agli altri elementi»,
 * then «rimuovi [la sfocatura] anche da popup modale») and its machinery on 26/11/2026: nothing
 * sampled it any more, and every surface still walked its ancestors to find a source.
 */
Rectangle {
    id: gf

    property color tint: Theme.glassTint
    property real  alpha: Theme.glassAlpha

    color: Qt.rgba(tint.r, tint.g, tint.b, alpha)
}
