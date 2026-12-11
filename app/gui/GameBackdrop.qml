import QtQuick
import QtQuick.Window

import Theme 1.0
import GameArt 1.0

/*
 * ── A game's wallpaper, full screen (9.0.0, plan phase 5, «Mensola») ─────────────────────────
 *
 * What the host page stands on, and what the game page and the curtains will (phases 6-7). In
 * order (plan §4.3):
 *   1. the game's wallpaper (GameArt: StreamTweak's GAMEART, or Steam by name), fading over the
 *      one before — with Reduce animations it simply replaces it;
 *   2. no wallpaper: the game's cover, blurred and darkened — 6.5.1's look (CoverAmbient);
 *   3. neither (Desktop, the host controls, a game without art): the host's own picture;
 *   4. nothing at all: Nebbia, in the medium tones the white logos read on.
 * Over the picture the veils of the mockup: a little all over, then from the top (the header),
 * from the left (the game's logo and words) and from the bottom (the rows and the status bar).
 * Dithered like Home's (a black ramp over a dark picture bands in 8 bits).
 *
 * It asks for nothing itself: the page asks GameArt for the game (ComputerModel.requestGameArt)
 * and this follows `GameArt.revision`.
 */
Item {
    id: gb

    // The game's name ("" for none), its cover, the host's picture (a local path).
    property string game: ""
    property url cover: ""
    property string hostPicture: ""
    // The all-over darkening; the Grid covers more of the picture and asks for more.
    property real veil: 0.15
    // The shade from the left, behind the logo and the facts (the Grid has none there).
    property bool leftShade: true

    readonly property string _hero: GameArt.revision >= 0 && game !== "" ? GameArt.hero(game) : ""
    readonly property bool hasWallpaper: _front.status === Image.Ready && String(_front.source) !== ""

    clip: true

    NebbiaBackground { anchors.fill: parent }

    // 3. The host's picture.
    Image {
        anchors.fill: parent
        visible: !gb.hasWallpaper && !coverLayer.drawing && gb.hostPicture !== ""
        source: gb.hostPicture !== "" ? "file:///" + gb.hostPicture : ""
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: false
        sourceSize.width: Math.max(1, Math.round(gb.width * Screen.devicePixelRatio))
        sourceSize.height: Math.max(1, Math.round(gb.height * Screen.devicePixelRatio))
    }

    // 2. The cover, blurred: only while there is no wallpaper.
    CoverAmbient {
        id: coverLayer
        visible: !gb.hasWallpaper
        source: gb.hasWallpaper ? "" : gb.cover
        overscan: Math.round(60 * Theme.uiScale)
        artOpacity: 0.5
    }

    // 1. The wallpaper: two layers taking turns, as HomeBackdrop's.
    property bool _aFront: true
    readonly property Image _front: _aFront ? heroA : heroB
    readonly property Image _back: _aFront ? heroB : heroA
    on_HeroChanged: {
        if (_hero === String(_front.source)) return
        _back.source = _hero
        _aFront = !_aFront
    }
    Component.onCompleted: heroA.source = _hero

    component Layer: Image {
        id: layer
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        horizontalAlignment: Image.AlignHCenter
        // Steam's library heroes keep their subject high: the top stays, the foot is cut.
        verticalAlignment: Image.AlignTop
        asynchronous: true
        cache: false
        sourceSize.width: Math.max(1, Math.round(gb.width * Screen.devicePixelRatio))
        sourceSize.height: Math.max(1, Math.round(gb.height * Screen.devicePixelRatio))
        readonly property bool front: layer === gb._front
        // 02/12/2026 (Marcello: «velo adattivo»): every wallpaper through shaders/picture.frag — a
        // light picture is dimmed until the words on it read (its average, from the last mip
        // level).
        layer.enabled: true
        layer.mipmap: true
        layer.effect: ShaderEffect {
            property real target: 0.15
            fragmentShader: "qrc:/picture.frag.qsb"
        }
        opacity: front && status === Image.Ready && String(source) !== "" ? 1 : 0
        Behavior on opacity {
            enabled: !Theme.reduceAnimations
            NumberAnimation { duration: 650; easing.type: Easing.InOutSine }
        }
    }
    Layer { id: heroA }
    Layer { id: heroB }

    // The veils, over any picture (not over Nebbia alone, which is already in medium tones).
    Item {
        anchors.fill: parent
        visible: gb.hasWallpaper || coverLayer.drawing || gb.hostPicture !== ""
        Rectangle { anchors.fill: parent; color: "#000000"; opacity: gb.veil }
        DitheredGradient {
            width: parent.width
            height: parent.height * 0.19
            orientation: Qt.Vertical
            stops: [ { pos: 0.0, color: "#a0000000" }, { pos: 1.0, color: "#00000000" } ]
        }
        DitheredGradient {
            visible: gb.leftShade
            width: parent.width * 0.73
            height: parent.height
            orientation: Qt.Horizontal
            stops: [ { pos: 0.0, color: "#90000000" }, { pos: 0.45, color: "#50000000" },
                     { pos: 1.0, color: "#00000000" } ]
        }
        DitheredGradient {
            y: parent.height * 0.65
            width: parent.width
            height: parent.height * 0.35
            orientation: Qt.Vertical
            stops: [ { pos: 0.0, color: "#00000000" }, { pos: 1.0, color: "#a0000000" } ]
        }
    }
}
