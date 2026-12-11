import QtQuick 2.15
import QtQuick.Effects

import Theme 1.0

/*
 * ── «Lastra»: the body of every popup (9.0.0, plan phase 2) ─────────────────────────────────
 *
 * docs/mockups/vetro/PopupVetroMockup.qml, form A (chosen 22/11/2026): one slab for every popup
 * (NavigableDialog, NavigableMessageDialog and the dialogs built as their own Popup — Power,
 * Update, Options…), so the app has one popup shape.
 *
 * ⚠️⚠️ 03/12/2026 (Marcello, variant A «Mica» of docs/mockups/serie/vetro-popup, after trying B
 * «Mica colorata»): the slab stands on the page behind it BLURRED, as Windows 11's Mica — strong blur,
 * the colours as they are, the theme's tint at glassFrostAlpha (0.80). At a flat 0.94 the page's titles
 * read through as ghosts; opaque was turned down.
 *
 * ⚠️ The page is captured ONCE when the popup shows (`live: false`), never per frame: that per-frame
 * blur, redone on every frame of the waves, is what the 25/11/2026 removal took away, and it must
 * not come back. Captured again only when the theme or the window changes while the popup is up.
 * The page is `stackView` (main.qml), which never holds a popup, so the capture cannot see itself;
 * the scrim lives in the overlay, so it is redrawn here as a veil over the blurred page.
 *
 * The scrim is the popup's, not this: LastraScrim for a modal popup in the middle, nothing for the
 * menus anchored to what opened them (§9.3). The buttons and selectors inside are ReliefFill.
 */
Item {
    id: lb

    // G8 D5: popups and the dock are rounded 24 (S2, 01/12/2026; was 18 legacy units, about 26).
    property real radius: Math.round(24 * Theme.k)

    readonly property Item _page: (typeof stackView !== "undefined" && stackView) ? stackView : null
    // Where the page stands in the window, taken at each capture. The slab's own place is read live
    // from the popup (its x / y in the overlay, which starts at the window's corner), not mapped:
    // a popup that changes size or is lifted by the keyboard moves, and a mapping taken through the
    // opening spring's scale would be off. Unscaled numbers, as the slab's own coordinates are.
    property point _pageOrigin: Qt.point(0, 0)

    function _capture() {
        if (!_page || !visible) return
        var p = _page.mapToItem(null, 0, 0)
        _pageOrigin = Qt.point(p.x, p.y)
        snap.scheduleUpdate()
    }
    // A beat after showing, and once more after the opening spring, when the slab has its place.
    Timer { id: captureSoon; interval: 0; onTriggered: lb._capture() }
    Timer { id: captureSettled; interval: 260; onTriggered: lb._capture() }
    onVisibleChanged: if (visible) { captureSoon.restart(); captureSettled.restart() }
    Connections {
        target: Theme
        function onChanged() { if (lb.visible) captureSettled.restart() }
    }
    Connections {
        target: lb._page
        function onWidthChanged()  { if (lb.visible) captureSettled.restart() }
        function onHeightChanged() { if (lb.visible) captureSettled.restart() }
    }

    // The floating shadow, under the frosted page (GlassPanel's own would darken the slab from inside
    // now that its fill lets the page through).
    RectangularShadow {
        anchors.fill: parent
        radius: lb.radius
        offset.y: Math.round(16 * Theme.uiScale)
        blur: Math.round(48 * Theme.uiScale)
        spread: -Math.round(8 * Theme.uiScale)
        color: Qt.rgba(0, 0, 0, Theme.glassShadowAlpha)
    }

    // The page behind, blurred, in the slab's shape.
    Item {
        id: frost
        anchors.fill: parent
        visible: lb._page !== null
        clip: true
        layer.enabled: visible
        layer.effect: MultiEffect {
            autoPaddingEnabled: false
            blurEnabled: true
            blur: 1.0
            blurMax: 64
            blurMultiplier: 1.0
            saturation: 0.0
            maskEnabled: true
            maskSource: shape
            // The mask's soft edge as a soft edge (04/12/2026, Marcello: grey pixels at the corners).
            // With the defaults any alpha above 0 kept the dark page at FULL opacity, so the frosted
            // page stood a hair outside the slab's curve; as in every other mask of the app.
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
        ShaderEffectSource {
            id: snap
            sourceItem: lb._page
            live: false
            hideSource: false
            x: lb._pageOrigin.x - (lb.parent ? lb.parent.x : 0) - lb.x
            y: lb._pageOrigin.y - (lb.parent ? lb.parent.y : 0) - lb.y
            width: lb._page ? lb._page.width : 0
            height: lb._page ? lb._page.height : 0
            // A third of the size: it is blurred out of all detail anyway.
            textureSize: Qt.size(Math.max(1, Math.round(width / 3)), Math.max(1, Math.round(height / 3)))
        }
        // The scrim the page has behind a modal popup (LastraScrim), which the capture does not hold.
        Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, Theme.light ? 0.30 : 0.40) }
    }
    Rectangle { id: shape; anchors.fill: parent; radius: lb.radius; visible: false; layer.enabled: true }

    GlassPanel {
        anchors.fill: parent
        radius: lb.radius
        popup: true
        shadow: false
        alphaOverride: lb._page ? Theme.glassFrostAlpha : -1
    }
}
