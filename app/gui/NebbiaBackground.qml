import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Effects

import Theme 1.0

/*
 * ── «Nebbia», the default background of 9.0.0 (plan §1, §6.1) ───────────────────────────────
 *
 * Five soft blots of one colour and two hues beside it, drawn at 192 × 108, blurred and then
 * stretched to the item — the blur, ten times smaller, becomes a haze with no edges. Drawn in
 * code, no picture.
 *
 * `tone` is the colour: Theme.homeColor by default — the theme's accent, or the theme's own
 * colour from Settings → Interface → Background colour.
 *
 * ⚠️ Medium tones in Light as well (§6.1, decided 23/11/2026): the games' logos are white, and on
 * the pale Nebbia of the mockup a white logo vanished. So Light is a lighter haze than Dark but
 * never pale — dark enough for white text with a shadow (StageText). The numbers are a first
 * guess, to be judged on the bench and on the SER9 (GDI captures, not HDR screenshots).
 *
 * An invisible dither on top breaks the ramp's 8-bit steps: stretched this much, a blur bands.
 */
Item {
    id: nb

    property color tone: Theme.homeColor
    /*
     * Medium tones in Light (true, Home's — white logos and light words on it, §6.1), or the
     * pale haze of the mockup (false, Settings' — 23/11/2026: Settings has text straight on its
     * background, in the theme's dark tones, and no logos).
     */
    property bool midTones: true
    // [x, y, radius] on a 1920 × 1080 canvas, hue shift, lightness (Dark), alpha.
    readonly property var _blobs: [
        [260, 160, 420, 0.00, 0.17, 1],
        [1560, 140, 480, 0.06, 0.13, 1],
        [1150, 960, 600, -0.05, 0.16, 1],
        [120, 1000, 360, 0.03, 0.09, 1],
        [1800, 760, 360, 0.00, 0.22, 0.9]
    ]
    readonly property real _hue: tone.hslHue < 0 ? 0 : tone.hslHue
    readonly property bool _light: Theme.light

    readonly property bool _pale: _light && !midTones
    function _shade(dh, l, a) {
        var h = (_hue + dh + 1) % 1
        var s = Math.min(1, tone.hslSaturation * (_pale ? 0.38 : _light ? 0.45 : 0.55))
        // Light: a medium haze, 0.30 at the floor to about 0.48 in the brightest blot; pale, the
        // mockup's (0.93 less a little per blot).
        return Qt.hsla(h, s, _pale ? 0.93 - (0.42 - l) * 0.55 : _light ? 0.30 + l * 0.8 : l, a)
    }
    readonly property color base: _pale  ? Qt.hsla(_hue, 0.12, 0.88, 1)
                                : _light ? Qt.hsla(_hue, 0.20, 0.27, 1)
                                :          Qt.hsla(_hue, 0.25, 0.045, 1)

    Rectangle { anchors.fill: parent; color: nb.base }

    Item {
        width: 192
        height: 108
        transform: Scale { xScale: nb.width / 192; yScale: nb.height / 108 }

        Rectangle {
            id: field
            anchors.fill: parent
            color: nb.base
            visible: false
            Repeater {
                model: nb._blobs
                Rectangle {
                    x: (modelData[0] - modelData[2]) / 10
                    y: (modelData[1] - modelData[2]) / 10
                    width: modelData[2] / 5
                    height: width
                    radius: width / 2
                    color: nb._shade(modelData[3], modelData[4], modelData[5])
                }
            }
        }
        MultiEffect {
            anchors.fill: parent
            source: field
            autoPaddingEnabled: false
            blurEnabled: true
            blur: 1.0
            blurMax: 48
            blurMultiplier: 0.6
        }
    }

    /*
     * A dither, not a grain (23/11/2026): one DEVICE pixel per texel and about ±1.5 levels of 255,
     * enough to break the 8-bit steps of a ramp stretched twenty times and too faint to be seen
     * as texture. The first build used the mockup's 3 % at logical pixels, which read as noise.
     */
    readonly property real _dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
    Image {
        width: nb.width * nb._dpr
        height: nb.height * nb._dpr
        scale: 1 / nb._dpr
        transformOrigin: Item.TopLeft
        source: "qrc:/res/glass_grain.png"
        fillMode: Image.Tile
        smooth: false
        opacity: 0.012
    }
}
