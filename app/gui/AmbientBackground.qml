import Theme 1.0
import QtQuick 2.15

/*
 * The app's floor: charcoal at the top, washed with the accent towards the bottom.
 *
 * Extracted from AppShell so the screens that cover it whole — quitting, the PIN pad — stand
 * on the same ground instead of on a flat rectangle. The wash is derived rather than fixed:
 * a hardcoded green would have made the accent a lie the moment the user chose anything else.
 *
 * ⚠️ Drawn through DitheredGradient and not as a Rectangle gradient, and that is not
 * belt-and-braces. This is the worst banding case in the app: the green channel travels
 * 21 → 34 across seventy percent of the window, so a plain 8-bit ramp lays down one hard
 * edge every fifty pixels, in the dark end where they show most. Reported as "quelle bande
 * veramente brutte" and it was exactly that.
 *
 * 6.0.0: plus the waves above the wash — see AmbientWaves. The dither stays underneath
 * it and is still what keeps the ramp clean; the mockup that preceded this showed exactly
 * what the floor looks like without it.
 */
Item {
    id: ambient
    anchors.fill: parent

    /**
     * A host is streaming right now. The waves run twice as fast while it is. Only AppShell
     * sets it; the quit and launch screens leave it false and get the normal drift.
     */
    property bool streaming: false

    /** How far the waves have risen, 0..1 — see AmbientWaves.rise. Only AppShell drives it,
     *  from the opening animation. The quit and launch screens stand on a floor in place. */
    property real rise: 1.0

    /**
     * Draw the waves at all (6.1.0). They belong to Home, Settings and the PIN pad only; every
     * other screen standing on this floor — the host page, the launch and quit screens —
     * keeps the wash and nothing on it. Hidden, the layer's FrameAnimation stops too.
     */
    property bool waves: true

    /**
     * Dark whatever the theme (7.0.0). The launch curtain and the quit screen stay dark in
     * Light: they lead into the stream and out of it, and what they show is the game's cover.
     */
    property bool dark: false

    /** How strong the waves are drawn (AmbientWaves.strength), 1 = as designed. */
    property real waveStrength: 1.0

    /** The waves held still, and how far they had travelled — see AmbientWaves.frozen (8.6.0). */
    property bool frozen: false
    readonly property real flowTime: wavesLayer.flowTime

    // The stops below, for the update screen to hand over (8.6.0).
    // S1 (Marcello, 01/12/2026): at the top the floor turns to the theme's colour, darkened — not
    // to grey. Dark: the accent over near-black; Light: the accent over a floor a step darker.
    // Light since 02/12/2026 (variant D «Specchio» of docs/mockups/serie/onde, Marcello): shaded as
    // the Dark floor is — the accent at the top (30 %) and at the foot (22 %), neutral in the middle
    // (3 %), the lightness nearly flat. It used to go a step darker at the top (34 % over the floor
    // darkened ×1.22) with a foot barely tinted (8 %).
    // 03/12/2026 (variant H «Velato» of docs/mockups/serie/onde/OndeSfumate.qml, Marcello): the
    // accent at the top much fainter — 8 % in Dark, 10 % in Light, was 24 % and 30 % — fading out
    // through a fourth stop at 35 % instead of running straight to the middle; the foot a little
    // fainter too (16 %, 14 %).
    readonly property bool _lightFloor: Theme.light && !dark
    function _acc(base, share) { return Qt.tint(base, Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, share)) }
    readonly property color topColor:  _lightFloor ? _acc(_floor, 0.10) : _acc("#07090a", 0.08)
    readonly property color top2Color: _lightFloor ? _acc(_floor, 0.05) : _acc("#0c0f11", 0.04)
    readonly property color midColor:  _acc(_floor, _lightFloor ? 0.02 : 0.04)
    readonly property color footColor: _acc(_floor, _lightFloor ? 0.14 : 0.16)
    // What the waves are drawn in (AmbientWaves._ink).
    readonly property color waveColor: wavesLayer.ink

    readonly property color _floor: dark ? "#151515" : Theme.floor

    DitheredGradient {
        anchors.fill: parent
        orientation: Qt.Vertical
        stops: [
            // Theme.floor (7.0.0): #151515 in Dark as before, grey-blue in Light. The foot takes
            // half the accent in Light (8% against 20%): on a light floor the same share reads as
            // a coloured wash rather than a hint — it turned the lower third pink with Rose.
            { pos: 0.0, color: ambient.topColor },
            { pos: 0.35, color: ambient.top2Color },
            { pos: 0.7, color: ambient.midColor },
            { pos: 1.0, color: ambient.footColor }
        ]
    }

    AmbientWaves {
        id: wavesLayer
        anchors.fill: parent
        frozen: ambient.frozen
        visible: ambient.waves
        speed: ambient.streaming ? 2.0 : 1.0
        rise: ambient.rise
        dark: ambient.dark
        strength: ambient.waveStrength
    }
}
