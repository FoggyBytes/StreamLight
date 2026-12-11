import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Effects

import Theme 1.0

/*
 * ── Home's background, and Settings' (9.0.0, «A · Quadro», 25/11/2026) ───────────────────────
 *
 * Two grounds (docs/mockups/vetro/HomeTesseraMockup.qml, alternative A):
 *
 *   • OUTSIDE the tile — the brand, the host pill, the clock, the status bar — the app's floor
 *     and its waves exactly as in 8.8.4 (AmbientBackground + AmbientWaves; Marcello, 25/11/2026:
 *     «erano più caratteristiche e identitarie» — a first try put the waves over Nebbia, and its
 *     blots read as a glow that 8.8.4 never had). What stands there draws in the theme's colours.
 *     The same floor is Settings', the StreamTweak section's, a host's profiles' and the
 *     opening's: AppShell keeps this one item under all of them, with the tile hidden, so the
 *     waves are one set on one clock across those pages.
 *   • the TILE (`tileRect`, HostStage's place, rounded and shadowed): Nebbia in medium tones, or
 *     the selected host's own picture (Options → Background, per host and per theme) when
 *     Settings → Interface → Home background is Picture. Dark in both themes — the games' logos
 *     are white — darkened by the host's `dim` (0–0.6) and shaded from the left, where Continue
 *     stands. The dock inside it is dark glass.
 *
 * `tileShown` false ("Add a host"): the tile fades away and the slab stands on the ground.
 *
 * A new picture fades in over the old one (host changed, picture changed); with Reduce animations
 * it simply replaces it. Nebbia is always underneath: it shows while a picture loads, and when it
 * cannot be read.
 *
 * AppShell draws this under the pages, behind the status bar too.
 */
Item {
    id: hb

    // A local path, or "" for Nebbia.
    property string picture: ""
    // 0..1
    property real dim: 0.30
    // Where the tile is, in this item's coordinates, and its corners.
    property rect tileRect: Qt.rect(0, 0, width, height)
    property real tileRadius: 0
    property bool tileShown: true
    // The tile's own fade on top of tileShown's (the opening animation holds Home back).
    property real tileOpacity: 1.0
    // How far the waves have risen (the opening animation, AmbientBackground.rise).
    property real waveRise: 1.0

    readonly property bool showingPicture: _front.status === Image.Ready && _front.source != ""

    // ── The floor and the waves of 8.8.4 ──
    AmbientBackground {
        rise: hb.waveRise
        // docs/mockups/serie/onde (Marcello, 02/12/2026): Dark C — under the veil below, the waves
        // 1.7 times stronger so they still read; Light D «Specchio» — 1.3 times.
        waveStrength: Theme.light ? 1.2 : 1.5     // variant H, 03/12/2026 (was 1.3 / 1.7)
    }
    // The dark theme's floor, darker (Marcello, 01/12/2026): he tried it as a veil that came down
    // with the focus on Continue, dropped the change of light and kept the dark floor. A fixed
    // veil over the floor and its waves, under the tile; none in the light theme. 0.80 at first,
    // 0.60 since 02/12/2026 (variant C of docs/mockups/serie/onde: «scurito troppo»).
    Rectangle {
        anchors.fill: parent
        color: "#030607"
        opacity: Theme.light ? 0 : 0.60
        visible: opacity > 0
    }

    // ── The tile ──
    Item {
        id: tile
        x: hb.tileRect.x
        y: hb.tileRect.y
        width: hb.tileRect.width
        height: hb.tileRect.height
        readonly property real radius: hb.tileRadius
        visible: opacity > 0 && width > 0 && height > 0
        property real _shown: hb.tileShown ? 1 : 0
        Behavior on _shown {
            enabled: !Theme.reduceAnimations
            NumberAnimation { duration: Theme.motionBase; easing.type: Easing.InOutSine }
        }
        opacity: _shown * hb.tileOpacity

        RectangularShadow {
            anchors.fill: parent
            radius: tile.radius
            offset.y: Math.round(10 * Theme.uiScale)
            blur: Math.round(34 * Theme.uiScale)
            spread: -Math.round(4 * Theme.uiScale)
            color: Qt.rgba(0, 0, 0, Theme.light ? 0.22 : 0.5)
        }

        // What the tile shows, cut to its corners.
        Item {
            id: tileBody
            anchors.fill: parent
            layer.enabled: true
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: tileMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }

            NebbiaBackground { anchors.fill: parent }

            // Two layers that take turns, so one picture can fade over the other.
            Layer { id: picA }
            Layer { id: picB }

            // The darkening and the shades, over a picture only.
            Item {
                anchors.fill: parent
                opacity: hb.showingPicture ? 1 : 0
                Behavior on opacity {
                    enabled: !Theme.reduceAnimations
                    NumberAnimation { duration: Theme.motionSlow }
                }
                Rectangle { anchors.fill: parent; color: "#000000"; opacity: hb.dim }
                // ⚠️ Dithered, never a Rectangle gradient: a black ramp over a dark picture bands
                // in 8 bits (23/11/2026; backend/gradientimage.h).
                DitheredGradient {
                    width: parent.width * 0.62
                    height: parent.height
                    orientation: Qt.Horizontal
                    stops: [ { pos: 0.0, color: "#90000000" }, { pos: 1.0, color: "#00000000" } ]
                }
                // The same invisible dither as Nebbia's (one device pixel, ~±1.5 levels).
                Image {
                    readonly property real _dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
                    width: parent.width * _dpr
                    height: parent.height * _dpr
                    scale: 1 / _dpr
                    transformOrigin: Item.TopLeft
                    source: "qrc:/res/glass_grain.png"
                    fillMode: Image.Tile
                    smooth: false
                    opacity: 0.012
                }
            }
        }
        Rectangle {
            id: tileMask
            anchors.fill: parent
            radius: tile.radius
            visible: false
            layer.enabled: true
        }
    }

    readonly property Image _front: _aFront ? picA : picB
    readonly property Image _back: _aFront ? picB : picA
    property bool _aFront: true

    // A path (the host's picture) or already a URL (a game's wallpaper from GameArt, Home C).
    function _url(p) { return p === "" ? "" : /^(file|qrc|https?):/.test(p) ? p : "file:///" + p }
    onPictureChanged: {
        var u = _url(picture)
        if (u === String(_front.source)) return
        _back.source = u
        _aFront = !_aFront
    }
    Component.onCompleted: picA.source = _url(picture)

    component Layer: Image {
        id: layer
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        horizontalAlignment: Image.AlignHCenter
        verticalAlignment: Image.AlignVCenter
        asynchronous: true
        cache: false
        // ⚠️ The WINDOW's size in device pixels, never a fixed cap: at 2560 a 4K window drew the
        // picture enlarged and soft (23/11/2026). Not the tile's either: a window resize would
        // reload the picture at every step of the tile's size.
        sourceSize.width: Math.max(1, Math.round(hb.width * Screen.devicePixelRatio))
        sourceSize.height: Math.max(1, Math.round(hb.height * Screen.devicePixelRatio))
        readonly property bool front: layer === hb._front
        // ⚠️ No adaptive veil here (Marcello, 04/12/2026): a light wallpaper stays light on Home's
        // tile, under the host's dim and the shade from the left only. shaders/picture.frag (a light
        // picture dimmed until the words read, 02/12/2026) is the host page's alone (GameBackdrop).
        opacity: front && status === Image.Ready ? 1 : 0
        Behavior on opacity {
            enabled: !Theme.reduceAnimations
            NumberAnimation { duration: Theme.motionSlow; easing.type: Easing.InOutSine }
        }
    }
}
