import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5
import SdlGamepadKeyNavigation 1.0

/*
 * Host "Options" — a MENU anchored to the dock's Options button (9.0.0, 26/11/2026).
 *
 * Marcello, alternative B of docs/mockups/vetro/EvoluzioneMockup.qml (topic 3): Options is opened
 * from a button, so by the rule of plan §9.3 it is a menu beside what opened it, not a popup in
 * the middle — a column of entries (a monochrome icon, the name, a note on the right; Delete last,
 * in red, under a hairline), no veil over the page. Until 9.0.0 it was a centred 4 × 2 grid of
 * tiles with colour emoji (the only colour picture in the app, drawn by Windows' emoji font).
 *
 * Same contract as before: items [{ kind, icon, iconSource?, label, danger?, disabled?, reason?,
 * note?, since?, winMark?, glyph? }], chosen(kind); it opens on the entry chosen last (by kind). D-pad
 * up/down, A/Enter/Space activates, B/Esc closes; hover moves the cursor only with the mouse.
 */
Popup {
    id: dlg

    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }

    property string hostName: ""
    property var    items: []
    property Item   anchorItem: null
    // S27 (04/12/2026): the profiles' X menu opens BESIDE its entry, to the right, its top on the
    // entry's — a list item, not a button at the bottom of the screen.
    property bool   beside: false
    signal chosen(string kind)

    // The entry the cursor was on last time: Options opens on it again (7.0.0), by kind.
    property string _lastKind: ""
    function _indexOfKind(kind) {
        for (var i = 0; i < dlg._count; i++) if (dlg.items[i].kind === kind) return i
        return -1
    }
    readonly property int _count: items ? items.length : 0
    // G8 (S2, 01/12/2026): rows 48 high, the menu 480 wide, 8 inside.
    readonly property int _rowH: Math.round(48 * Theme.k)

    // The menu takes the status bar while it is open (G1 D6.2): A Choose · B Close.
    property var appShell: null
    readonly property var barHints: [
        { btn: "A", key: "Enter", act: qsTr("Choose"), kind: "choose" },
        { btn: "B", key: "Esc",   act: qsTr("Close"),  kind: "close" }
    ]
    function barAction(kind) {
        if (kind === "choose") list._activate()
        else if (kind === "close") dlg.close()
    }
    onAboutToHide: if (appShell) appShell.releaseBar(dlg)

    // ⚠️ HomeScreen imports Controls 2.2, without Overlay: the parent is set here.
    parent: Overlay.overlay
    modal: true
    // A menu: nothing over the page (plan §9.3).
    Overlay.modal: Item {}
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: Math.round(8 * Theme.k)
    width: Math.round(480 * Theme.k)
    property bool _above: true
    transformOrigin: beside ? Popup.TopLeft : (_above ? Popup.BottomRight : Popup.TopRight)
    enter: PopEnter { fromScale: 0.9 }
    exit: PopExit {}

    background: LastraBackground {}

    // Above the button, its right edge on the button's; below it when there is no room above.
    function _place() {
        if (!parent) return
        var margin = _px(16), gap = _px(10)
        if (!anchorItem) {
            x = (parent.width - width) / 2
            y = (parent.height - height) / 2
            return
        }
        var p = anchorItem.mapToItem(parent, 0, 0)
        if (beside) {
            x = Math.min(p.x + anchorItem.width + gap, parent.width - width - margin)
            y = Math.max(margin, Math.min(p.y, parent.height - height - margin))
            return
        }
        _above = p.y - gap - height >= margin
        y = _above ? p.y - gap - height : Math.min(parent.height - height - margin, p.y + anchorItem.height + gap)
        x = Math.max(margin, Math.min(p.x + anchorItem.width - width, parent.width - width - margin))
    }

    // The icon of an entry: one monochrome set (Windows' own icon font), drawn in the text colour.
    function _glyph(kind) {
        switch (kind) {
        case "wake":         return ""   // power
        case "wakeMac":      return ""   // lightning
        case "testNetwork":  return ""   // wi-fi bars
        case "pyrowaveTest": return ""   // diagnostic
        case "theme":        return Theme.light ? "\uE708" : "\uE706"   // moon · sun
        case "viewDetails":  return ""   // info
        case "rename":       return ""   // edit
        case "background":   return ""   // photo
        case "delete":       return ""   // delete
        case "updateHost":   return ""   // sync
        case "linkSpeed":    return ""   // ethernet
        default:             return ""   // more
        }
    }
    // Windows 11 names it Segoe Fluent Icons, Windows 10 Segoe MDL2 Assets — same code points.
    readonly property string _iconFamily: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
                                          ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"

    contentItem: ListView {
        id: list
        implicitHeight: contentHeight
        height: contentHeight
        model: dlg.items
        focus: true
        interactive: false
        keyNavigationEnabled: true
        keyNavigationWraps: false
        currentIndex: 0
        spacing: 0
        onCurrentIndexChanged: if (dlg.opened && currentIndex >= 0 && currentIndex < dlg._count)
                                   dlg._lastKind = dlg.items[currentIndex].kind

        function _activate() {
            if (currentIndex >= 0 && currentIndex < dlg._count) {
                var it = dlg.items[currentIndex]
                if (it.disabled === true) return
                dlg.chosen(it.kind)
            }
        }
        Keys.onReturnPressed: function(event) { _activate(); event.accepted = true }
        Keys.onEnterPressed:  function(event) { _activate(); event.accepted = true }
        Keys.onSpacePressed:  function(event) { _activate(); event.accepted = true }

        delegate: Item {
            id: row
            width: list.width
            // Delete stands under a hairline of its own.
            height: dlg._rowH + (_danger ? dlg._px(9) : 0)
            readonly property bool _sel:      list.currentIndex === index
            readonly property bool _danger:   modelData.danger === true
            readonly property bool _disabled: modelData.disabled === true
            readonly property bool _hasImg:   modelData.iconSource !== undefined && modelData.iconSource !== ""
            readonly property color _ink:     _danger ? Theme.danger : Theme.text

            Rectangle {
                visible: row._danger
                x: dlg._px(10); width: parent.width - dlg._px(20); height: 1
                y: dlg._px(4)
                color: Theme.line
            }
            Rectangle {
                id: cell
                anchors.left: parent.left; anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: dlg._rowH
                // Concentric with the menu (G8 D5, Marcello 01/12/2026): the menu's radius less
                // the room between them, so the two curves run parallel.
                radius: Math.max(0, dlg.background.radius - dlg.padding)
                color: row._sel ? Qt.rgba(row._danger ? Theme.danger.r : Theme.accentFill.r,
                                          row._danger ? Theme.danger.g : Theme.accentFill.g,
                                          row._danger ? Theme.danger.b : Theme.accentFill.b, 0.16)
                                : (rowMouse.containsMouse ? Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
                                                          : "transparent")
                opacity: row._disabled ? 0.4 : 1.0      // G4 D5
                FocusGlow {
                    anchors.fill: parent; radius: parent.radius
                    inset: true
                    visible: row._sel && SdlGamepadKeyNavigation.inputMode === "key"
                    hue: row._danger ? Theme.danger : (Theme.light ? Theme.ink : Theme.accentFill)
                }

                // The icon: Tailscale keeps its own mark (an SVG in both themes), the Windows
                // mark its four squares; everything else from the icon font.
                Item {
                    id: iconBox
                    x: dlg._px(12)
                    anchors.verticalCenter: parent.verticalCenter
                    width: dlg._px(22); height: dlg._px(22)
                    Image {
                        // A little under the box (Marcello, 01/12/2026): the Tailscale mark filled it
                        // and stood bigger than the font icons beside it.
                        anchors.centerIn: parent
                        width: dlg._px(17); height: width
                        visible: row._hasImg
                        source: modelData.iconSource || ""
                        sourceSize.width: width * 3; sourceSize.height: height * 3
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                    Grid {
                        anchors.centerIn: parent
                        visible: !row._hasImg && modelData.winMark === true
                        columns: 2; spacing: dlg._px(2)
                        Repeater {
                            model: ["#6CD2FE", "#4ACFFF", "#38C0FF", "#20AEFF"]
                            Rectangle { required property string modelData; width: dlg._px(9); height: dlg._px(9); color: modelData }
                        }
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: !row._hasImg && modelData.winMark !== true
                        text: modelData.glyph !== undefined ? modelData.glyph : dlg._glyph(modelData.kind)
                        font.family: dlg._iconFamily
                        font.pixelSize: dlg._px(18)
                        color: row._ink
                    }
                }
                Row {
                    anchors.left: iconBox.right; anchors.leftMargin: dlg._px(12)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: dlg._px(8)
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        // Names from Windows can be longer than the menu (9.5.0, the microphones).
                        width: Math.min(implicitWidth, row.width - dlg._px(58))
                        elide: Text.ElideRight
                        text: modelData.label
                        color: row._ink
                        font.family: Theme.family
                        font.pixelSize: Theme.pxBody
                        font.weight: row._sel ? Font.DemiBold : Font.Normal
                    }
                    NewBadge {
                        anchors.verticalCenter: parent.verticalCenter
                        since: modelData.since || ""
                    }
                }
                // Why a greyed entry is greyed, or a fact worth seeing before choosing it
                // (PyroWave Test: when it last ran, and its answer).
                Text {
                    anchors.right: parent.right; anchors.rightMargin: dlg._px(12)
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, dlg._px(150))
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignRight
                    text: row._disabled ? (modelData.reason || "") : (modelData.note || "")
                    color: Theme.text3
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: row._disabled ? Qt.ArrowCursor : Qt.PointingHandCursor
                    // Hover moves the cursor only with the mouse in hand (#24).
                    onEntered: if (SdlGamepadKeyNavigation.inputMode !== "key") list.currentIndex = index
                    onClicked: if (!row._disabled) dlg.chosen(modelData.kind)
                }
            }
        }
    }

    onAboutToShow: {
        list.currentIndex = Math.max(0, dlg._indexOfKind(dlg._lastKind))
        dlg._place()
        if (appShell) appShell.takeOverBar(dlg)
    }
    onHeightChanged: if (visible) dlg._place()
    onOpened: list.forceActiveFocus()
    onClosed: { if (typeof stackView !== "undefined" && stackView) stackView.forceActiveFocus() }
}
