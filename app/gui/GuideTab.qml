import QtQuick
import QtQuick.Controls

import Theme 1.0
import InputHints 1.0

/*
 * ── Settings → Guide ────────────────────────────────────────────────────────────────────────────
 *
 * The lessons (GuideCatalog) as a list on the left, the one in focus playing on the right
 * (GuidePlayer) — Marcello, 22/12/2026. One list under headings: StreamLight's own lessons first,
 * then what StreamTweak on the host adds. No tabs or selector between the two, by his choice.
 *
 * Moving along the list changes the lesson, so the pad never has to open or close anything: up / down
 * the lessons, left / right the steps, X pause, A to the setting the lesson is about.
 *
 * ⚠️ In Settings the D-pad's up and down are Tab with and without Shift (sdlgamepadkeynavigation),
 * and the keyboard's own arrows are arrows: both are handled.
 */
Item {
    id: tab

    property bool shown: true
    property real pageHeight: 0
    property var  lesson: null
    signal go(string goes)

    implicitHeight: pageHeight

    function _px(n) { return Math.round(n * Theme.uiScale) }
    readonly property int _gap: Math.round(16 * Theme.k)

    GuideCatalog { id: catalog }

    // What the list draws: a heading before each group, then its lessons.
    readonly property var _rows: {
        var out = []
        if (!_seen) return out
        for (var g = 0; g < catalog.groups.length; g++) {
            var ls = catalog.inGroup(catalog.groups[g].key)
            if (ls.length === 0) continue
            out.push({ group: catalog.groups[g], lesson: null })
            for (var i = 0; i < ls.length; i++) out.push({ group: null, lesson: ls[i] })
        }
        return out
    }
    // Nothing is read or built until the tab is first looked at: Settings makes all its tabs each time
    // it opens. The lesson to open on is AppShell.guideLesson, else the first.
    property bool   _seen: false
    property string _openOn: ""
    onShownChanged: if (shown) _open()
    Component.onCompleted: if (shown) _open()
    function _open() {
        if (_seen) return
        _seen = true
        lesson = catalog.byId(_openOn) || catalog.ordered()[0]
    }
    function openOn(id) { _openOn = id }
    // ⚠️ Settings asks for the focus before the tab shows: it opens the list itself.
    function focusFirst() { _open(); _focusLesson(lesson ? lesson.id : "") }
    function _focusLesson(id) {
        for (var i = 0; i < rowRepeater.count; i++) {
            var it = rowRepeater.itemAt(i)
            if (it && it.lesson && it.lesson.id === id) { it.row.forceActiveFocus(Qt.TabFocusReason); return }
        }
    }
    // Up and down stop at the ends, as every list of the app (G1 D9.3).
    function _move(d) {
        var ls = catalog.ordered()
        for (var i = 0; i < ls.length; i++) {
            if (!lesson || ls[i].id !== lesson.id) continue
            if (i + d >= 0 && i + d < ls.length) _focusLesson(ls[i + d].id)
            return
        }
    }
    // The status bar's prompts while this tab is up.
    readonly property var barHints: {
        var h = []
        if (lesson) {
            h.push({ btn: "A", key: "Enter", act: lesson.button, kind: "settings:go" })
            h.push({ btn: "X", key: "X", act: player.paused ? qsTr("Play") : qsTr("Pause"), kind: "settings:pause" })
            h.push({ btn: "DPADX", key: "◀ ▶", act: qsTr("Step"), kind: "settings:step" })
        }
        h.push({ btn: "LB", key: "PgUp", act: "", kind: "prevTab" })
        h.push({ btn: "RB", key: "PgDn", act: qsTr("Tab"), kind: "nextTab" })
        h.push({ btn: "B", key: "Esc", act: qsTr("Back"), kind: "back" })
        return h
    }
    function barAction(kind) {
        if (kind === "go") _go()
        else if (kind === "pause") player.paused = !player.paused
        else if (kind === "step") player.goTo(player._scene ? (player._scene.step + 1) % 3 : 0)
    }
    // A shortcut's lesson leads to its row for the pad or for the keyboard, whichever is in use.
    function _go() { if (lesson) go(!InputHints.padActive && lesson.kbGoes ? lesson.kbGoes : lesson.goes) }

    // The capture tool's way in: a lesson, held at a moment (-1 = playing).
    function devShow(id, t) {
        var l = catalog.byId(id)
        if (!l) return
        lesson = l
        _focusLesson(id)
        player.devTime = t
    }

    // ── The list ──
    Item {
        id: list
        width: Math.round(440 * Theme.k)
        height: parent.height

        GlassPanel { anchors.fill: parent; radius: tab._px(18); shadow: false }

        Flickable {
            id: listFlick
            // Inside the card on every side, so a name scrolled away is cut clear of the round corners.
            x: tab._px(8); y: tab._px(9)
            width: parent.width - x - tab._px(3)
            height: parent.height - 2 * y
            contentWidth: width
            contentHeight: rows.height
            clip: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ThemedScrollBar { }

            // The heading above comes into view with the first name under it.
            function reveal(i) {
                var it = rowRepeater.itemAt(i)
                if (!it) return
                var above = i > 0 ? rowRepeater.itemAt(i - 1) : null
                var top = rows.y + (above && !above.lesson ? above.y : it.y)
                var bottom = rows.y + it.y + it.height
                var m = tab._px(30)
                contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height),
                           top - m < contentY ? top - m
                         : bottom + m > contentY + height ? bottom + m - height : contentY))
            }

            Column {
                id: rows
                // The bar has a gutter of its own while there is one: it never touches a name.
                width: parent.width - tab._px(listFlick.contentHeight > listFlick.height ? 18 : 5)
                Repeater {
                    id: rowRepeater
                    model: tab._rows
                    delegate: Item {
                        id: cell
                        required property int index
                        required property var modelData
                        readonly property bool _st: modelData.group !== null && modelData.group.key === "streamtweak"
                        readonly property var lesson: modelData.lesson
                        readonly property alias row: rowBtn
                        width: rows.width
                        height: lesson ? rowBtn.height : headingText.implicitHeight + heading.y + tab._px(6)

                        // Between a group and the next, Settings' own hairline (RowSeparator).
                        Rectangle {
                            visible: !cell.lesson && cell.index > 0
                            x: tab._px(12); y: tab._px(6)
                            width: parent.width - 2 * x; height: 1
                            color: Theme.line
                        }
                        // The heading, StreamTweak's with its mark before the same words.
                        Row {
                            id: heading
                            visible: !cell.lesson
                            x: tab._px(12)
                            y: tab._px(cell.index === 0 ? 8 : 20)
                            spacing: tab._px(7)
                            Image {
                                visible: cell._st
                                width: tab._px(18); height: width
                                source: cell._st ? "qrc:/res/streamtweak_logo.png" : ""
                                sourceSize: Qt.size(width * 2, height * 2)
                                fillMode: Image.PreserveAspectFit
                                mipmap: true
                                anchors.verticalCenter: headingText.verticalCenter
                            }
                            Label {
                                id: headingText
                                text: cell.modelData.group ? cell.modelData.group.title : ""
                                font.family: Theme.family; font.pixelSize: Theme.pxSmall; font.bold: true
                                font.capitalization: Font.AllUppercase; font.letterSpacing: Theme.uiScale
                                color: Theme.text2
                            }
                        }
                        Button {
                            id: rowBtn
                            visible: cell.lesson !== null
                            readonly property bool _cur: cell.lesson !== null && tab.lesson !== null
                                                         && cell.lesson.id === tab.lesson.id
                            width: parent.width
                            height: Math.round(44 * Theme.k)
                            // Material's own insets and paddings, or the row is not its size.
                            padding: 0; verticalPadding: 0; horizontalPadding: 0; leftPadding: 0; rightPadding: 0
                            topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                            focusPolicy: Qt.StrongFocus

                            // The cursor is the choice: arriving on a name plays it.
                            onActiveFocusChanged: if (activeFocus && cell.lesson) {
                                tab.lesson = cell.lesson
                                listFlick.reveal(cell.index)
                            }
                            Keys.onReturnPressed: tab._go()
                            Keys.onEnterPressed:  tab._go()
                            Keys.onSpacePressed:  tab._go()
                            Keys.onLeftPressed:  player.step(-1)
                            Keys.onRightPressed: player.step(1)
                            Keys.onUpPressed:    tab._move(-1)
                            Keys.onDownPressed:  tab._move(1)
                            Keys.onTabPressed: function(event) { tab._move((event.modifiers & Qt.ShiftModifier) ? -1 : 1) }
                            Keys.onBacktabPressed: tab._move(-1)
                            Keys.onPressed: function(event) {
                                if (event.key !== Qt.Key_Menu && event.key !== Qt.Key_X) return
                                if (!event.isAutoRepeat) player.paused = !player.paused
                                event.accepted = true
                            }

                            HoverState { id: hov }
                            background: Item {
                                readonly property real radius: tab._px(18 - 8)   // concentric with the card
                                // At rest a name has no box of its own: the list is one surface.
                                Rectangle {
                                    anchors.fill: parent
                                    radius: parent.radius
                                    readonly property color c: rowBtn._cur ? Theme.accentFill : Theme.tintBase
                                    color: Qt.rgba(c.r, c.g, c.b, rowBtn._cur ? 0.18 : hov.active ? 0.08 : 0)
                                }
                                FocusGlow { anchors.fill: parent; visible: hov.keyFocused; radius: parent.radius; inset: true }
                            }
                            contentItem: Item {
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    x: tab._px(12)
                                    width: parent.width - 2 * x
                                    text: cell.lesson ? cell.lesson.name : ""
                                    elide: Text.ElideRight
                                    font.family: Theme.family; font.pixelSize: Theme.pxBody; font.weight: Font.Medium
                                    color: Theme.text
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── The lesson ──
    GuidePlayer {
        id: player
        anchors.left: list.right; anchors.leftMargin: tab._gap
        anchors.right: parent.right
        height: parent.height
        lesson: tab.lesson
        shown: tab.shown
        onGo: tab._go()
    }
}
