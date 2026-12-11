import QtQuick 2.15

import Theme 1.0

/*
 * ── The page behind a «Lastra» popup (9.0.0, plan phase 2) ─────────────────────────────────
 *
 * A modal popup in the middle sets this as its Overlay.modal: the page under it darkened — 40 %
 * black in Dark, 30 % in Light, as in docs/mockups/vetro/PopupVetroMockup.qml, form A. Under
 * Reduce transparency it is the old scrim (Theme.scrim).
 *
 * ⚠️ Darkened only since 25/11/2026 (Marcello: «rimuovi [la sfocatura] anche da popup modale»):
 * the page behind a modal popup is no longer blurred, as in 8.8.4.
 *
 * The menus anchored to what opened them (the profile list, Background, the palette, the small
 * editors over a dialog) have no scrim at all (§9.3): `Overlay.modal: Item {}`.
 */
Rectangle {
    color: Qt.rgba(0, 0, 0, Theme.light ? 0.30 : 0.40)
}
