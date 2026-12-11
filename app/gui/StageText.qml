import QtQuick 2.15
import QtQuick.Effects

import Theme 1.0

/*
 * ── Text standing straight on a picture or on Nebbia (9.0.0, §9.6 rule 2) ───────────────────
 *
 * Light words with a soft shadow, in both themes: on a background the app does not choose the
 * shadow is what keeps them readable (Home's brand, clock and Continue, the status bar over a
 * wallpaper). Text on glass is ordinary text in Theme colours — not this.
 *
 * A Text in every other respect; `secondary` switches to the dimmer stage colour. The shadow is a
 * layer, so keep this for the few words that need it, not for lists.
 */
Text {
    id: st

    property bool secondary: false
    property bool shadow: true

    color: secondary ? Theme.stageText2 : Theme.stageText
    font.family: Theme.family

    layer.enabled: shadow
    layer.effect: MultiEffect {
        shadowEnabled: true
        shadowColor: "#000000"
        shadowOpacity: 0.55
        shadowBlur: 0.5
        shadowVerticalOffset: Math.max(1, Math.round(2 * Theme.uiScale))
        shadowHorizontalOffset: 0
    }
}
