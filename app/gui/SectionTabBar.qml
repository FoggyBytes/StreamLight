import QtQuick 2.15

import Theme 1.0
import SystemProperties 1.0

/*
 * ── The tab strip of Settings, as a component (6.0.0) ────────────────────────────────────
 *
 * One strip for the places that split settings into sections: the Settings screen and the
 * StreamTweak section. Written once so they are identical by construction — the same labels,
 * the same selection, the same LB/RB ring. (The host profile and per-game dialogs used it too
 * until 8.8.0, which gave them one list in sections instead.)
 *
 * `tabs` is a list of { label } or { icon }, with `dim: true` for a tab that can be visited but
 * has nothing to show yet (8.0.0, the host section), and `since: "x.y.z"` for a NEW beside the
 * label in the release that added it (9.4.0).
 *
 * ⚠️ 9.0.0 (Settings «A · Schede», docs/mockups/vetro/SettingsVetroMockup.qml): the strip is a
 * PILL OF GLASS centred in the space it is given, the tabs inside it, the current one the accent
 * as a tint (20 %) under its 70 % line — the Material TabBar and its sliding underline are gone
 * (they were what Marcello wanted on tabs until the glass, 05/11/2026). No grey line under it.
 * The pill hugs its tabs; when they do not fit, their padding shrinks before anything else.
 *
 * ⚠️ The ring WRAPS — see cycle(). And the strip never takes focus: sections are switched with
 * LB/RB or the mouse, never by walking onto the tabs with the D-pad.
 */
Item {
    id: root

    property var tabs: []
    property int currentIndex: 0
    readonly property int count: tabs ? tabs.length : 0

    // The caller's own scale, so the strip matches the rows under it.
    property real u: Theme.uiScale
    function _px(n) { return Math.round(n * u) }

    function cycle(dir) {
        if (count <= 0) return
        currentIndex = (currentIndex + dir + count) % count
    }

    implicitHeight: _px(48)

    readonly property int _inset: _px(5)
    readonly property int _gap: _px(2)
    readonly property int _fontPx: Theme.pxSmall
    readonly property int _iconPx: _px(26)

    // The tabs' natural padding, and what is left of it when the pill would not fit.
    readonly property real _textWidths: {
        var w = 0
        for (var i = 0; i < tabsRow.children.length; ++i) {
            var c = tabsRow.children[i]
            if (c._content !== undefined) w += c._content
        }
        return w
    }
    readonly property real _padMax: _px(17)
    readonly property real _pad: count <= 0 ? _padMax
        : Math.max(_px(4), Math.min(_padMax,
              (width - 2 * _inset - (count - 1) * _gap - _textWidths) / (2 * count)))

    GlassPanel {
        id: pill
        anchors.centerIn: parent
        height: parent.height
        width: Math.min(parent.width, tabsRow.width + 2 * root._inset)
        // A rounded rectangle, not a pill (26/11/2026, Marcello): the shape of every other control;
        // the tabs' radius plus the inset, so the two curves run together.
        radius: root._px(8) + root._inset
        // A strip of controls, not a panel: the short shadow of the Rilievo controls.
        shadow: false

        Row {
            id: tabsRow
            anchors.centerIn: parent
            spacing: root._gap

            Repeater {
                model: root.tabs

                Item {
                    id: tab
                    readonly property bool _current: root.currentIndex === index
                    readonly property bool _icon: modelData.icon !== undefined
                    readonly property string _since: modelData.since !== undefined ? modelData.since : ""
                    readonly property bool _new: _since.length > 0 && SystemProperties.versionString === _since
                    readonly property real _content: (_icon ? root._iconPx : tabLabel.implicitWidth)
                                                     + (_new ? newBadge.implicitWidth + root._px(7) : 0)

                    width: _content + 2 * root._pad
                    height: pill.height - 2 * root._inset

                    HoverState { id: hov }

                    Rectangle {
                        anchors.fill: parent
                        radius: root._px(8)   // a button's corner (26/11/2026), not a pill
                        color: tab._current ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.20)
                             : hov.active   ? Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
                             :                "transparent"
                        border.width: tab._current ? 1.5 : 0
                        border.color: Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.7)
                        Behavior on color {
                            enabled: !Theme.reduceAnimations
                            ColorAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
                        }
                    }

                    Row {
                        anchors.centerIn: parent
                        spacing: root._px(7)
                        // A tab with nothing to show yet (`dim`): greyed, still reachable.
                        opacity: modelData.dim === true ? (tab._current ? 0.6 : 0.4) : 1

                        Text {
                            id: tabLabel
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !tab._icon
                            text: modelData.label !== undefined ? modelData.label : ""
                            font.family: Theme.family
                            font.pixelSize: root._fontPx
                            font.bold: true
                            // In capitals again since 9.4.0 (G5 D6, 22/12/2026), spaced less than before S33.
                            font.capitalization: Font.AllUppercase; font.letterSpacing: 0.8 * root.u
                            color: tab._current ? Theme.text : Theme.text2
                        }
                        Image {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: tab._icon
                            // A shade taller than the labels beside it, not a badge: a mark has
                            // to carry at a glance where a word carries by shape. The source is
                            // far larger than 26 px even at 4K and 200 %, hence `smooth`.
                            height: root._iconPx
                            width: root._iconPx
                            source: tab._icon ? modelData.icon : ""
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            mipmap: true
                            opacity: tab._current ? 1.0 : 0.55
                        }
                        NewBadge {
                            id: newBadge
                            anchors.verticalCenter: parent.verticalCenter
                            since: tab._since
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.currentIndex = index
                    }
                }
            }
        }
    }
}
