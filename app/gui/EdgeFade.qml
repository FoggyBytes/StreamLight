import QtQuick
import QtQuick.Effects

import Theme 1.0

/*
 * ── A view's edges that fade (9.0.0, 25/11/2026) ─────────────────────────────────────────────
 *
 * Marcello: «elementi parzialmente nascosti non sfumano» — a row of cards, a list, a page of
 * cards that scrolls was cut by its clip in a straight line, the shadow and the focus's glow
 * with it. Declared beside a Flickable (a ListView is one), this fades its content out over
 * `size` at the edge where more of it lies beyond — and only there, and only while there is
 * more: a view at rest with everything in it is drawn as before, without a layer.
 *
 *   EdgeFade { view: cardsView; vertical: false }
 *
 * It sets the view's layer itself (layer.effect: a MultiEffect masked by this gradient), so the
 * screen that uses it needs no import of its own. Not on a view whose layer is already used.
 */
Item {
    id: ef

    property Flickable view: null
    property bool vertical: true
    property real size: Math.round(40 * Theme.uiScale)

    readonly property real _len: !view ? 1 : Math.max(1, vertical ? view.height : view.width)
    readonly property bool _start: view !== null
        && (vertical ? view.contentY > view.originY + 1 : view.contentX > view.originX + 1)
    readonly property bool _end: view !== null
        && (vertical ? view.contentY + view.height < view.originY + view.contentHeight - 1
                     : view.contentX + view.width < view.originX + view.contentWidth - 1)
    readonly property bool active: view !== null && (_start || _end)
    readonly property real _f: Math.min(0.45, size / _len)

    width: view ? view.width : 0
    height: view ? view.height : 0
    visible: false
    layer.enabled: true

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: ef.vertical ? Gradient.Vertical : Gradient.Horizontal
            GradientStop { position: 0.0;        color: ef._start ? "transparent" : "white" }
            GradientStop { position: ef._f;      color: "white" }
            GradientStop { position: 1 - ef._f;  color: "white" }
            GradientStop { position: 1.0;        color: ef._end ? "transparent" : "white" }
        }
    }

    Component {
        id: fx
        MultiEffect {
            maskEnabled: true
            maskSource: ef
            // The threshold in the middle of the ramp, softened across all of it: a threshold of
            // 0 lets everything through (the first build cut as before).
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
    }

    function _hook() {
        if (!view) return
        view.layer.effect = fx
        view.layer.enabled = Qt.binding(function() { return ef.active })
    }
    onViewChanged: _hook()
    Component.onCompleted: _hook()
}
