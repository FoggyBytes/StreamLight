import QtQuick 2.15
import QtQuick.Controls 2.15

import Theme 1.0
import StreamingPreferences 1.0
import SdlGamepadKeyNavigation 1.0

/*
 * The profile list (8.7.1, issue #53) — variant A «Tendina» of docs/mockups/profili.
 *
 * With ten profiles and more, stepping through them one at a time with LT/RT (Q/E) skipped
 * past the one being looked for. This drops from the profile badge on the Home card and lists
 * Global and every profile with what it changes, in the words of the badges under the host's
 * name, which is what tells one dock from another — in the order set in Profiles (8.8.0).
 *
 * Opened by Start / W and by a click on the badge, on Home only. ⚠️ 8.7.1 also opened it by
 * holding LT/RT, on Home and on the host page; 8.8.0 dropped both (Marcello, 13/11/2026). The
 * D-pad (↑↓) moves, A chooses, B closes without changing anything; LT/RT do nothing while it
 * is open.
 *
 * Built like Options (HostOptionsDialog): a Popup on the overlay with the dialogs' card, line,
 * radius and scrim, the shared spring in and out. Its own file because HomeScreen imports
 * Controls 2.2, which has no Overlay.
 *
 * ⚠️ The host is held by uuid, never by row: the list stays open for as long as the user
 * likes, and a host renamed, found or removed meanwhile moves every row (§80.2).
 */
Popup {
    id: pop

    parent: Overlay.overlay
    modal: true
    focus: true
    // 9.0.0 (plan §9.3): a menu anchored to the badge — no scrim, the page stays as it is.
    Overlay.modal: Item {}
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    // Grows out of the badge: from its top edge when it opens below it, from its bottom when
    // there was no room below and it opens above.
    transformOrigin: _above ? Popup.BottomLeft : Popup.TopLeft
    enter: PopEnter { fromScale: 0.92 }
    exit: PopExit {}

    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }

    property var    computerModel: null
    property string hostUuid: ""
    property string hostName: ""
    // What it drops from: the profile badge. Placed under it, or over it near the bottom.
    property Item   anchorItem: null

    // Emitted after the choice has been applied, with the slot (-1 = Global).
    signal chosen(int slot)

    property var  _entries: []
    property int  _activeSlot: -1          // read once per opening, in _load()
    property bool _above: false

    // S4 (01/12/2026): built like Options (S2) - no header, no footer (the status bar carries the
    // keys, G1 D6.2), rows 48 high inside 8 of room, the cursor's corners concentric with the
    // slab's (24 - 8 = 16, G8 D5). Global first, a hairline under it.
    readonly property int _k8:      Math.round(8 * Theme.k)
    readonly property int _rowH:    Math.round(48 * Theme.k)
    readonly property int _divH:    Math.round(9 * Theme.k)       // the room of the line under Global
    // Opened above a badge at the foot of the screen (Home's dock) seven rows reached over the
    // header; _place() lets in only the rows that fit, the rest scroll.
    property int _fitRows: 7
    readonly property int _rows:    Math.min(_fitRows, Math.max(1, _entries.length))
    readonly property int _listH:   _rows * _rowH + (_entries.length > 1 ? _divH : 0)

    // 8.8.3 (#54): as wide as its longest row, so a name is never cut - only at the window's edge
    // do the settings give way. Measured in _load(), once per opening.
    FontMetrics {
        id: nameMetrics
        font.family: Theme.family
        font.pixelSize: Theme.pxBody
        font.weight: Font.DemiBold
    }
    FontMetrics {
        id: badgeMetrics
        font.family: Theme.family
        font.pixelSize: Theme.pxCaption
        font.weight: Font.Medium
    }
    property real _rowTextW: 0
    readonly property int _nameX:   Math.round(32 * Theme.k)      // the name, after the dot of the profile in use
    readonly property int _gap:     Math.round(32 * Theme.k)      // between the name and its badges
    readonly property int _sumPad:  Math.round(12 * Theme.k)      // from the badges to the row's edge
    readonly property int _bPad:    Math.round(20 * Theme.k)      // a badge's 10 each side, as in the dock
    readonly property int _bGap:    Math.round(6 * Theme.k)       // between two badges
    readonly property int _chrome:  2 * _k8 + _nameX + _gap + _sumPad
    readonly property int _cellRadius: Math.max(0, Math.round(24 * Theme.k) - _k8)

    // The 8 of room is inside the list, not the popup's padding: the list clips, and the cursor's
    // ring needs that room on every side.
    padding: 0
    width: Math.max(Math.round(480 * Theme.k),
                    Math.min(Math.ceil(_rowTextW) + _chrome,
                             parent ? parent.width - 2 * _px(16) : Math.round(480 * Theme.k)))
    height: _listH + 2 * _k8

    // The status bar while the list is open (G1 D6.2): A Use, B Close.
    property var appShell: null
    readonly property var barHints: [
        { btn: "A", key: "Enter", act: qsTr("Use"),   kind: "use" },
        { btn: "B", key: "Esc",   act: qsTr("Close"), kind: "close" }
    ]
    function barAction(kind) {
        if (kind === "use") pop._choose(list.currentIndex)
        else if (kind === "close") pop.close()
    }
    onAboutToHide: if (appShell) appShell.releaseBar(pop)

    // 9.0.0: the slab of glass (LastraBackground).
    background: LastraBackground {}

    function _index() {
        return computerModel ? computerModel.indexOfUuid(hostUuid) : -1
    }

    // The same words as the badges under the host's name (HostStage, the host page's
    // configuration line): the global preferences with the profile's own values on top.
    // Audio is left out — it is the same on almost every profile and the row is short.
    function _summary(ov) {
        function pick(k, d) { return (ov && ov[k] !== undefined) ? ov[k] : d }
        var w = pick("width", StreamingPreferences.width)
        var h = pick("height", StreamingPreferences.height)
        var res = (w === 3840 && h === 2160) ? "4K"
                : (w === 2560 && h === 1440) ? "1440p"
                : (w === 1920 && h === 1080) ? "1080p"
                : (w === 1280 && h === 720)  ? "720p"
                : w + "×" + h
        var parts = [res,
                     pick("fps", StreamingPreferences.fps) + " FPS",
                     (pick("bitrate", StreamingPreferences.bitrateKbps) / 1000).toFixed(0) + " Mbps"]
        if (pick("hdr", StreamingPreferences.enableHdr))
            parts.push("HDR")
        var c = pick("codec", StreamingPreferences.videoCodecConfig)
        if (c === 1) parts.push("H.264")
        else if (c === 2) parts.push("HEVC")
        else if (c === 4) parts.push("AV1")
        else if (c === 5) parts.push("PyroWave")
        return parts
    }

    // How wide a row's badges are: each word plus its 10 each side, 6 between two.
    function _badgesW(parts) {
        var w = 0
        for (var i = 0; i < parts.length; i++)
            w += badgeMetrics.advanceWidth(parts[i]) + _bPad + (i > 0 ? _bGap : 0)
        return w
    }

    function _load() {
        var idx = _index()
        if (idx < 0) { _entries = []; return }
        // 8.8.0: in the order chosen with Sort in Profiles (A–Z, Created or Custom).
        var order = computerModel.hostProfileOrder(idx)
        var e = [{ slot: -1, name: qsTr("Global"), sum: _summary({}) }]
        for (var i = 0; i < order.length; i++) {
            var s = order[i]
            e.push({ slot: s, name: computerModel.hostProfileName(idx, s),
                     sum: _summary(computerModel.hostProfileSettings(idx, s)) })
        }
        _activeSlot = computerModel.hostActiveProfile(idx)
        var widest = 0
        for (var k = 0; k < e.length; k++)
            widest = Math.max(widest, nameMetrics.advanceWidth(e[k].name) + _badgesW(e[k].sum))
        _rowTextW = widest
        _entries = e
        var at = 0
        for (var j = 0; j < e.length; j++) if (e[j].slot === _activeSlot) at = j
        list.currentIndex = at
    }

    function _place() {
        if (!anchorItem || !parent) return
        var p = anchorItem.mapToItem(parent, 0, 0)
        var gap = _px(10), margin = _px(16)
        var below = p.y + anchorItem.height + gap
        // Below the badge with every row when they fit; otherwise above it, with only the rows
        // that fit under the header (the brand, the hosts' strip, the clock) — the rest scroll.
        _fitRows = 7
        _above = below + height > parent.height - margin
        if (_above) {
            var top = _px(120)
            var rowsAbove = Math.floor((p.y - gap - top - 2 * _k8 - _divH) / _rowH)
            _fitRows = Math.max(3, Math.min(7, rowsAbove))
        }
        y = _above ? Math.max(margin, p.y - height - gap) : below
        x = Math.max(margin, Math.min(p.x - _px(12), parent.width - width - margin))
    }

    function _choose(i) {
        if (i < 0 || i >= _entries.length) return
        var idx = _index()
        if (idx >= 0) {
            computerModel.setHostActiveProfile(idx, _entries[i].slot)
            chosen(_entries[i].slot)
        }
        close()
    }

    // The focus goes back where it was, as after every NavigableDialog — in onClosed, a beat
    // later, after Qt's own hand-over at the end of the exit.
    property Item _focusBefore: null
    onAboutToShow: {
        _focusBefore = (typeof window !== "undefined" && window) ? window.activeFocusItem : null
        _load()
        _place()
    }
    onOpened: {
        list.positionViewAtIndex(list.currentIndex, ListView.Center)
        list.forceActiveFocus()
        if (appShell) appShell.takeOverBar(pop)
    }
    onClosed: {
        var f = _focusBefore
        _focusBefore = null
        Qt.callLater(function() {
            if (f && f.visible && f.enabled) f.forceActiveFocus()
            else if (typeof stackView !== "undefined" && stackView) stackView.forceActiveFocus()
        })
    }

    contentItem: Item {
        ListView {
            id: list
            anchors.fill: parent
            clip: true
            topMargin: pop._k8
            bottomMargin: pop._k8
            model: pop._entries
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: true
            keyNavigationWraps: false
            highlightFollowsCurrentItem: false
            // Keeps the cursor in view as it moves (the highlight does not, it is drawn by the row).
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            Keys.onPressed: function(event) {
                // The list moves with the D-pad (↑↓) only (12/11/2026, Marcello). LT/RT and Q/E
                // do nothing while it is open — taken here, or they would reach the page behind
                // and step the profile under the list.
                if (event.key === Qt.Key_F14 || event.key === Qt.Key_Q
                        || event.key === Qt.Key_F15 || event.key === Qt.Key_E) {
                    event.accepted = true
                } else if (event.key === Qt.Key_F18 || event.key === Qt.Key_W) {
                    // Start / W opened it on Home: the same key puts it away.
                    pop.close(); event.accepted = true
                }
            }
            Keys.onReturnPressed: function(event) { pop._choose(currentIndex); event.accepted = true }
            Keys.onEnterPressed:  function(event) { pop._choose(currentIndex); event.accepted = true }
            Keys.onSpacePressed:  function(event) { pop._choose(currentIndex); event.accepted = true }

            // The bar lives in the right-hand 8, where the cursor's ring is drawn: shown with the mouse
            // in hand (no ring then), hidden with the pad (the faded last row says there is more).
            // Out of the list's own layout (a scroll bar parented elsewhere keeps its anchors): its
            // stroke in the middle of the right-hand 8, and only along the slab's straight side,
            // never across the rounded corners (01/12/2026, Marcello).
            ScrollBar.vertical: ThemedScrollBar {
                parent: list.parent
                visible: size < 1.0 && SdlGamepadKeyNavigation.inputMode !== "key"
                anchors.right: parent.right
                anchors.rightMargin: Math.round(pop._k8 / 2 - width / 2)
                anchors.top: parent.top
                anchors.topMargin: Math.round(24 * Theme.k)
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Math.round(24 * Theme.k)
            }

            delegate: Item {
                id: row
                // ⚠️ A vertical ListView puts every delegate at x 0, so the inset is the cell's own
                // (01/12/2026: with `x` here the row ran to the slab's left edge).
                width: list.width
                // Global carries the hairline that sets it apart from the profiles (S4, Marcello).
                height: pop._rowH + (index === 0 && pop._entries.length > 1 ? pop._divH : 0)

                readonly property bool _cursor: ListView.isCurrentItem
                readonly property bool _active: pop._activeSlot === modelData.slot
                readonly property bool _pointer: SdlGamepadKeyNavigation.inputMode !== "key"

                Rectangle {
                    visible: index === 0 && pop._entries.length > 1
                    x: 2 * pop._k8; width: parent.width - 4 * pop._k8; height: 1
                    y: pop._rowH + Math.floor(pop._divH / 2)
                    color: Theme.line
                }

                Rectangle {
                    id: cell
                    // 8 from the slab on every side, so the two curves run parallel (G8 D5); the
                    // scroll bar sits in the right-hand 8, outside the row.
                    x: pop._k8
                    width: parent.width - 2 * pop._k8
                    height: pop._rowH
                    // Concentric with the slab (G8 D5): its radius less the room between them.
                    radius: pop._cellRadius
                    // The cursor as in Options: a tint under the ring. The profile in use is the
                    // dot alone (G4 D3); the mouse's hover only with the mouse in hand.
                    color: row._cursor ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.16)
                         : (rowMouse.containsMouse && row._pointer)
                           ? Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
                           : "transparent"
                    FocusGlow {
                        anchors.fill: parent; radius: parent.radius
                        inset: true
                        visible: row._cursor && SdlGamepadKeyNavigation.inputMode === "key"
                    }
                    Behavior on color {
                        enabled: !Theme.reduceAnimations
                        ColorAnimation { duration: Theme.motionFast }
                    }

                    // The profile in use: a dot (G4 D3).
                    Rectangle {
                        x: Math.round(14 * Theme.k)
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.round(8 * Theme.k); height: width; radius: width / 2
                        color: Theme.ink
                        visible: row._active
                    }
                    Label {
                        id: nameLabel
                        x: pop._nameX
                        anchors.verticalCenter: parent.verticalCenter
                        // In full (8.8.3): only a window narrower than the name itself cuts it.
                        width: Math.min(implicitWidth, parent.width - x - pop._sumPad)
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: modelData.name
                        color: Theme.text
                        font.family: Theme.family
                        font.pixelSize: Theme.pxBody
                        font.weight: (row._cursor || row._active) ? Font.DemiBold : Font.Normal
                    }
                    // The settings in badges, as under the host's name in the dock (S4, Marcello).
                    // What gives way when the window is too narrow for both: cut on the left.
                    Item {
                        anchors.right: parent.right
                        anchors.rightMargin: pop._sumPad
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(badges.implicitWidth,
                                        Math.max(0, parent.width - nameLabel.x - nameLabel.width
                                                    - pop._gap - pop._sumPad))
                        height: badges.implicitHeight
                        clip: width < badges.implicitWidth
                        Row {
                            id: badges
                            anchors.right: parent.right
                            spacing: pop._bGap
                            Repeater {
                                model: modelData.sum
                                Item {
                                    height: Math.round(28 * Theme.k)
                                    width: badgeText.implicitWidth + pop._bPad
                                    ReliefFill {
                                        anchors.fill: parent
                                        radius: Math.round(8 * Theme.k)
                                        u: pop._u
                                    }
                                    Text {
                                        id: badgeText
                                        anchors.centerIn: parent
                                        text: modelData
                                        color: Theme.text2
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxCaption
                                        font.weight: Font.Medium
                                    }
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        // Hover moves the cursor only with the mouse in hand, as in Options: a
                        // pointer parked over the list must not move the pad's row (#24).
                        onEntered: if (row._pointer) list.currentIndex = index
                        onClicked: pop._choose(index)
                    }
                }
            }
        }
        EdgeFade { view: list }
    }
}
