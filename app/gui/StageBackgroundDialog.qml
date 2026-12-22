import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3
import QtQuick.Dialogs
import QtQuick.Effects

import Theme 1.0
import SdlGamepadKeyNavigation 1.0

/*
 * ⚠️ 12/12/2026 (9.2.0, issue #60; Marcello, variant A of docs/mockups/last-played): «Last played»
 * Off/On is the first row, per host and the same in both themes. Off: Home's tile shows the
 * background, Desktop (9.3.0) and the dock (HomeScreen hands the stage no last game), the Game tile leaves the
 * row and the cursor skips it, and a stored "@game" stays stored but reads as the colour — here
 * (the Colour tile ticked, Darkness off) and on Home (AppShell). On again brings it back as it was.
 *
 * ⚠️ 10/12/2026 (Marcello, variant B of docs/mockups/sfondo-tema): «Same in Light and Dark» at the
 * top. On (a host that never had a Light picture of its own): one row, "Picture", and Light shows
 * what Dark shows. Off: two rows, "Dark theme" and "Light theme", each with its own tick, each
 * written into its theme whichever is on screen (ComputerModel.setHostStageBackgroundFor). Turning
 * it off starts Light from a copy of Dark, so nothing moves until a row changes; turning it on
 * forgets Light's own. Darkness stays one for both themes (Marcello, 10/12/2026). Up to then the
 * popup changed only the theme on screen ("Background · Dark theme").
 *
 * ⚠️ 08/12/2026 (Marcello, variant A): three choices in the one row — Colour (Nebbia in the colour
 * below), Game (the wallpaper of the game Play would start, stored as "@game"; the colour
 * while there is none) and a picture from this PC (Choose… and the recent ones). Home's tile no
 * longer changes with the focus, and Darkness starts at 0 %.
 *
 * ⚠️ 9.0.0 (plan phase 1): there is no card any more. The picture is Home's full-screen
 * background, and the slider is how much it is DARKENED (0–60 %, default 30 — Marcello,
 * 23/11/2026: «oscurità dello sfondo», replacing Card opacity). Home behind the popup is still
 * the preview.
 *
 * ⚠️ 26/11/2026 (Marcello: Home background and Background colour «lì non hanno senso» in
 * Settings, the background is chosen here): the first tile is Nebbia — no picture, which is
 * what X (Clear) does too — and under the slider the colour Nebbia is drawn in, Accent or Custom.
 * That colour is one for every host, per theme, as it was in Settings; the row says so.
 *
 * (7.0.0-8.8.x:) A host's background: a picture over the card, and how much of the waves shows
 * through the card. A small popup centred on the right side of Home,
 * beside the card — which stays whole on the left and IS the preview.
 *
 * ⚠️ No colours. Up to 7.0.0's first build a host could have a hue of its own (a swatch, a
 * colour taken from a cover, a pair derived from a picture); that was dropped on 08/10/2026 by
 * decision. The card's colours are the theme's and the accent's.
 *
 * ⚠️ Moving the cursor over the pictures only moves the ring (09/10/2026): A picks the one
 * under it — and on Choose… opens the file dialog; A is always "Select". It used to pick as it
 * moved, so walking past a picture on the way back from Choose… put it on the card.
 *
 * ⚠️ B is BACK, and what is on the card stays (Marcello, 09/10/2026: «con B dovrei tornare
 * alla home, non cancellare… eliminando l'immagine»). Every change applies as it is made — a
 * picture picked with A, the slider as it moves — and every way out keeps it. There is no
 * Cancel: X clears the picture of the row the cursor is in. Until then B put back what the
 * popup had opened on, which with the pad read as "the picture I just picked was thrown away".
 *
 * ⚠️ What A, X and B do is said in the app's status bar, which the popup takes over while it is
 * open (AppShell.takeOverBar) — not in a footer of its own: with no scrim the bar stays in
 * sight, and two rows of prompts on screen at once read as two sets of controls.
 */
Popup {
    id: dlg

    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }
    // The picture tiles (S5, 01/12/2026): all three kinds rounded 8, as Choose… (G8 D5), the
    // picture cut to the same curve, and the one ring around each the same way.
    readonly property int _tileR: Math.round(8 * Theme.k)

    property string hostName: ""
    // The wallpaper of the game Play would start (HomeScreen.continueHero), "" without one.
    // Shown on the Game tile; what the host stores is the word "@game", never this picture.
    property string gameImage: ""
    // What the host is using now, per theme, so the current choices read as selected; and
    // whether the two themes share one (10/12/2026).
    property string currentImage: ""
    property string currentImageLight: ""
    property bool currentShared: true
    // Whether Home shows the last game played on this host (9.2.0, issue #60).
    property bool currentLastPlayed: true
    // How dark the picture is drawn on Home, in percent (9.0.0), and the slider's end.
    property int currentDim: 30
    property int dimMax: 60
    // Handed in by HomeScreen: where the recent pictures come from.
    property var computerModel: null
    property int hostIndex: -1
    // Handed in by HomeScreen: whose status bar says what A, X and B do while this is open.
    property var appShell: null
    // Handed in by HomeScreen: Home's dock. The popup stands on it (see _anchor).
    property Item dockItem: null

    // lightTheme: the theme it goes to — false for Dark, which is also both while they are shared.
    signal chosen(string imagePath, bool lightTheme)
    signal sharedChosen(bool shared)
    signal dimChosen(int percent)
    signal lastPlayedChosen(bool shown)

    // What each theme shows now, and whether they share one.
    property string _selDark: ""
    property string _selLight: ""
    property bool _shared: true
    property bool _lastPlayed: true
    // What a choice shows on Home: "@game" is the colour while Last played is off.
    function _shownAs(image) { return image === "@game" && !dlg._lastPlayed ? "" : image }
    property var _recent: []
    // The row the file dialog was opened from.
    property bool _fileForLight: false

    // The picture row the cursor is in, or null.
    readonly property var _activeRow: darkRow.activeFocus ? darkRow : lightRow.activeFocus ? lightRow : null

    // The status bar while the popup is open — see the note at the top.
    // S5 (01/12/2026): A says what it does where the cursor is — Use on a picture or on No picture,
    // Browse on Choose…, nothing on the slider and the colour row (A does nothing there); X on the
    // keyboard is X, as everywhere (G1: the keyboard is the pad one to one; Delete still works);
    // B Close, as Options and the profile list.
    readonly property var barHints: {
        var h = []
        if (dlg._activeRow)
            h.push({ btn: "A", key: "Enter", act: dlg._activeRow.cursor === 2 ? qsTr("Browse") : qsTr("Use"), kind: "select" })
        h.push({ btn: "X", key: "X",   act: qsTr("Clear"), kind: "clear" })
        h.push({ btn: "B", key: "Esc", act: qsTr("Close"), kind: "back" })
        return h
    }
    function barAction(kind) {
        if (kind === "select") { if (dlg._activeRow) dlg._activeRow.accept() }
        else if (kind === "clear") dlg._clear()
        else if (kind === "back") dlg.close()
    }

    modal: true
    Overlay.modal: Item {}
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: dlg._px(24)
    // At least 420, wider when the row of pictures needs it (five tiles with three recent ones).
    // The Game tile counts even while Last played hides it (9.2.0): the popup does not narrow
    // under the cursor as the switch moves.
    width: Math.max(dlg._px(420), darkRow.implicitWidth + 2 * dlg.padding + Math.round(24 * Theme.k)
                                  + (dlg._lastPlayed ? 0 : dlg._px(80) + Math.round(24 * Theme.k)))

    /*
     * ⚠️ 10/12/2026 (Marcello: «non mi piace il posizionamento… rendilo più armonico»): it stands
     * on the dock, flush with the dock's right edge, as far above it as the dock is above the
     * tile's foot, and never higher than that same distance from the tile's top. Centred in the
     * right half of the whole stage, the taller popup of two rows covered the dock's buttons and
     * stuck out past its right edge. Before 9.0.0: centred in the part of the stage right of the
     * card; earlier still docked to the window's right edge, or at a fixed 72 px over the date.
     *
     * x and y are set, not bound: the enter and exit transitions animate x, and an animated
     * property loses its binding — the second opening would start off screen. So the place is
     * worked out again whenever the window or the popup changes size while it is open.
     */
    function _parentWidth() { return dlg.parent ? dlg.parent.width : 1280 }
    function _parentHeight() { return dlg.parent ? dlg.parent.height : 720 }
    // The dock's right edge, the line just above it and the highest the popup may reach, in the
    // popup's parent; null without a dock (the popup then sits at the bottom right).
    function _anchor() {
        var tile = dlg.dockItem ? dlg.dockItem.parent : null
        if (!tile || !dlg.parent) return null
        var d = dlg.dockItem.mapToItem(dlg.parent, 0, 0, dlg.dockItem.width, dlg.dockItem.height)
        var t = tile.mapToItem(dlg.parent, 0, 0, tile.width, tile.height)
        var gap = (t.y + t.height) - (d.y + d.height)      // the dock's own margin in the tile
        return { right: d.x + d.width, bottom: d.y - gap, top: t.y + gap }
    }
    function _dockX() {
        var a = dlg._anchor()
        var right = a ? a.right : dlg._parentWidth() - dlg._px(24)
        return Math.max(0, Math.min(dlg._parentWidth() - width, right - width))
    }
    function _dockY() {
        var a = dlg._anchor()
        if (!a) return Math.max(0, dlg._parentHeight() - height - dlg._px(24))
        return Math.max(Math.max(0, a.top), a.bottom - height)
    }
    function _place() { x = dlg._dockX(); y = dlg._dockY() }
    onAboutToShow: {
        dlg._place()
        if (appShell) appShell.takeOverBar(dlg)
    }
    onAboutToHide: if (appShell) appShell.releaseBar(dlg)
    onWidthChanged: if (dlg.opened) dlg._place()
    onHeightChanged: if (dlg.visible) y = dlg._dockY()
    Connections {
        target: dlg.parent
        function onWidthChanged() { if (dlg.opened) dlg._place() }
        function onHeightChanged() { if (dlg.opened) dlg._place() }
    }

    // 9.0.0: the slab of glass (LastraBackground); anchored beside what it changes, no scrim (§9.3).
    background: LastraBackground {}

    // Arrives from the right with a small spring, and leaves the same way.
    enter: Transition {
        enabled: !Theme.reduceAnimations
        ParallelAnimation {
            NumberAnimation { property: "x"; from: dlg._parentWidth(); to: dlg._dockX()
                              duration: Theme.motionSlow; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.motionFast }
        }
    }
    exit: Transition {
        enabled: !Theme.reduceAnimations
        ParallelAnimation {
            NumberAnimation { property: "x"; to: dlg._parentWidth(); duration: Theme.motionBase; easing.type: Easing.InCubic }
            NumberAnimation { property: "opacity"; to: 0; duration: Theme.motionBase }
        }
    }

    // A theme's choice, applied at once: Home behind is the preview. While the themes are shared
    // the one row is Dark's, which Light follows.
    function _preview(image, lightTheme) {
        var light = lightTheme && !dlg._shared
        if (light) dlg._selLight = image
        else       dlg._selDark = image
        dlg.chosen(image, light)
    }

    function _dim() { return Math.round(dimRow.slider.value) }

    // X: the row the cursor is in, else the theme on screen.
    function _clear() {
        dlg._preview("", dlg._activeRow ? dlg._activeRow.lightTheme : Theme.light)
    }

    function _setShared(shared) {
        if (shared === dlg._shared) return
        dlg._shared = shared
        // Off starts Light from Dark's choice (the host stores a copy); On forgets Light's.
        dlg._selLight = dlg._selDark
        dlg.sharedChosen(shared)
        lightRow.cursor = darkRow.cursor
    }

    function _setLastPlayed(shown) {
        if (shown === dlg._lastPlayed) return
        dlg._lastPlayed = shown
        dlg.lastPlayedChosen(shown)
        // Off takes the Game tile away: a cursor on it goes to the colour, which is what it shows.
        if (!shown) {
            if (darkRow.cursor === 1) darkRow.cursor = 0
            if (lightRow.cursor === 1) lightRow.cursor = 0
        }
    }

    function _cursorFor(image) {
        var i = dlg._recent.indexOf(image)
        return i >= 0 ? i + 3 : dlg._shownAs(image) === "" ? 0 : image === "@game" ? 1 : 2
    }

    onOpened: {
        // The window may have changed size while the popup was sliding in.
        dlg._place()
        dlg._shared = dlg.currentShared
        dlg._lastPlayed = dlg.currentLastPlayed
        dlg._selDark = dlg.currentImage
        dlg._selLight = dlg.currentShared ? dlg.currentImage : dlg.currentImageLight
        dlg._recent = computerModel ? computerModel.recentStagePictures() : []
        // Set, not bound: a binding would break on the first move.
        dimRow.slider.value = dlg.currentDim
        darkRow.cursor = dlg._cursorFor(dlg._selDark)
        lightRow.cursor = dlg._cursorFor(dlg._selLight)
        // The row of the theme on screen.
        if (!dlg._shared && Theme.light) lightRow.forceActiveFocus()
        else darkRow.forceActiveFocus()
    }

    // Every way out keeps what is on the card: the last slider value is sent rather than lost
    // in the debounce, and the pictures join the recent ones.
    onClosed: {
        commitTimer.stop()
        dlg.dimChosen(dlg._dim())
        if (!computerModel) return
        var picked = [dlg._selDark]
        if (!dlg._shared) picked.push(dlg._selLight)
        for (var i = 0; i < picked.length; i++)
            if (picked[i] !== "" && picked[i] !== "@game")
                computerModel.rememberStagePicture(picked[i])
    }

    // The slider applies as it moves, a beat behind, so a held D-pad does not write the
    // registry on every step.
    Timer {
        id: commitTimer
        interval: 90
        onTriggered: dlg.dimChosen(dlg._dim())
    }

    // ── Pieces ───────────────────────────────────────────────────────────────
    component SectionTitle: Label {
        font.family: Theme.family
        font.pixelSize: Theme.pxCaption
        font.weight: Font.Medium
        font.capitalization: Font.AllUppercase; font.letterSpacing: Theme.uiScale
        color: Theme.text2
    }

    // The shape a picture is cut to: the tile's own rounded rectangle.
    component TileMask: Rectangle {
        radius: dlg._tileR
        visible: false
        layer.enabled: true
    }

    // One choosable picture. The ring is the app's one ring, the accent's (G4, S5 01/12/2026: it was
    // the text colour), and the focus does not grow the tile (G8 D1).
    component Choice: Item {
        id: choice
        property bool cursor: false
        property bool current: false
        property alias image: pic.source
        signal picked()
        signal hovered()

        implicitHeight: dlg._px(45)
        implicitWidth: Math.round(implicitHeight * 16 / 9)

        // The neon tube (FocusGlow) in the text's colour: the accent could be the picture's own.
        FocusGlow {
            anchors.fill: parent
            radius: dlg._tileR
            visible: choice.cursor
        }
        Rectangle {
            anchors.fill: parent
            radius: dlg._tileR
            color: Theme.cardHigh
            Image {
                id: pic
                anchors.fill: parent
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                sourceSize.width: 160
                visible: false
            }
            TileMask { id: picMask; anchors.fill: parent }
            MultiEffect {
                anchors.fill: parent
                source: pic
                maskEnabled: true
                maskSource: picMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }
            // The tick on the picture in use: white with a dark outline, readable on any picture.
            Label {
                anchors.centerIn: parent
                visible: choice.current
                text: "✓"
                color: "#ffffff"
                style: Text.Outline
                styleColor: Qt.rgba(0, 0, 0, 0.5)
                font.pixelSize: Theme.pxTitle
                font.bold: true
            }
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onEntered: if (SdlGamepadKeyNavigation.inputMode !== "key") choice.hovered()
            onClicked: choice.picked()
        }
    }

    /*
     * One theme's row of pictures (10/12/2026: the row that was the whole popup, now one per
     * theme). Three choices (Marcello, 08/12/2026, variant A): 0 the colour (Nebbia), 1 the game
     * Play would start ("@game"), 2 Choose…, then the recent pictures — a picture from this
     * PC. The cursor only moves the ring; A picks.
     * Room for the cursor's ring (S5, Marcello 01/12/2026): the ring stands about 10 off a tile,
     * so the tiles stand 24 apart — it never meets a neighbour.
     */
    component PictureRow: FocusScope {
        id: prow
        property bool lightTheme: false
        property string selected: ""
        // What it shows: "@game" reads as the colour while Last played is off (9.2.0).
        readonly property string _shown: dlg._shownAs(selected)
        property int cursor: 0
        readonly property int count: 3 + dlg._recent.length
        // The Game tile (1) is not there while Last played is off: the cursor steps over it.
        function _step(d) {
            var c = cursor + d
            if (c === 1 && !dlg._lastPlayed) c += d
            if (c >= 0 && c < count) cursor = c
        }
        // Where the cursor goes from the ends of the row (Up / Down).
        property var above: null
        property var below: null

        activeFocusOnTab: true
        implicitWidth: picRowItems.implicitWidth
        implicitHeight: picRowItems.implicitHeight

        // A: Choose… opens the file dialog; a picture is picked (and stays: see the note at the top).
        function accept() {
            if (cursor === 0) { dlg._preview("", lightTheme); return }
            if (cursor === 1) { dlg._preview("@game", lightTheme); return }
            if (cursor === 2) { dlg._fileForLight = lightTheme; fileDialog.open(); return }
            dlg._preview(dlg._recent[cursor - 3], lightTheme)
        }

        Row {
            id: picRowItems
            spacing: Math.round(24 * Theme.k)
            // No picture: the colour of the row below (26/11/2026). Shown as "Colour" — the
            // word Nebbia stays in the code (Marcello, 26/11/2026: not on screen).
            Item {
                id: nebbiaTile
                width: dlg._px(80); height: dlg._px(45)
                readonly property bool _cur: prow.activeFocus && prow.cursor === 0
                FocusGlow {
                    anchors.fill: parent
                    radius: dlg._tileR
                    visible: nebbiaTile._cur
                }
                Rectangle {
                    anchors.fill: parent
                    radius: dlg._tileR
                    color: Theme.cardHigh
                    NebbiaBackground { id: nebbiaPic; anchors.fill: parent; visible: false; layer.enabled: true }
                    TileMask { id: nebbiaMask; anchors.fill: parent }
                    MultiEffect {
                        anchors.fill: parent
                        source: nebbiaPic
                        maskEnabled: true
                        maskSource: nebbiaMask
                        maskThresholdMin: 0.5
                        maskSpreadAtMin: 1.0
                    }
                    Label {
                        anchors.centerIn: parent
                        text: prow._shown === "" ? "✓" : qsTr("Colour")
                        color: "#ffffff"
                        style: Text.Outline
                        styleColor: Qt.rgba(0, 0, 0, 0.5)
                        font.family: Theme.family
                        font.pixelSize: prow._shown === "" ? Theme.pxTitle : Theme.pxCaption
                        font.bold: true
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: if (SdlGamepadKeyNavigation.inputMode !== "key") { prow.forceActiveFocus(); prow.cursor = 0 }
                    onClicked: { prow.forceActiveFocus(); prow.cursor = 0; dlg._preview("", prow.lightTheme) }
                }
            }
            // The game Play would start: its wallpaper, whichever game that is
            // (08/12/2026). Without one yet, the colour shows on Home. Not offered while Last
            // played is off (9.2.0).
            Choice {
                visible: dlg._lastPlayed
                image: dlg.gameImage
                cursor: prow.activeFocus && prow.cursor === 1
                current: prow.selected === "@game"
                onHovered: { prow.forceActiveFocus(); prow.cursor = 1 }
                onPicked:  { prow.forceActiveFocus(); prow.cursor = 1; dlg._preview("@game", prow.lightTheme) }
                Label {
                    anchors.centerIn: parent
                    text: prow.selected === "@game" ? "✓" : qsTr("Game")
                    color: "#ffffff"
                    style: Text.Outline
                    styleColor: Qt.rgba(0, 0, 0, 0.5)
                    font.family: Theme.family
                    font.pixelSize: prow.selected === "@game" ? Theme.pxTitle : Theme.pxCaption
                    font.bold: true
                }
            }
            // Choose… opens the file dialog: the one way in a pad cannot finish.
            Rectangle {
                width: dlg._px(80); height: dlg._px(45)
                radius: dlg._tileR
                // Glass (05/11/2026): the wash, tinted by the accent under a 2 px border
                // with the cursor on it.
                readonly property bool _cur: prow.activeFocus && prow.cursor === 2
                color: _cur ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.14)
                            : Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
                // The 8.8.4 hairline at rest, as every control (25/11/2026); the focus has its own.
                border.width: _cur ? 0 : 1
                border.color: Theme.lineHigh
                FocusGlow { anchors.fill: parent; radius: parent.radius; visible: parent._cur }
                Column {
                    anchors.centerIn: parent
                    Label { anchors.horizontalCenter: parent.horizontalCenter; text: "+"; color: Theme.text; font.pixelSize: Theme.pxTitle; font.bold: true }
                    Label { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Choose…"); color: Theme.text2; font.family: Theme.family; font.pixelSize: Theme.pxCaption; font.bold: true }
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: { prow.forceActiveFocus(); prow.cursor = 2; dlg._fileForLight = prow.lightTheme; fileDialog.open() }
                }
            }
            Repeater {
                model: dlg._recent
                delegate: Choice {
                    required property string modelData
                    required property int index
                    image: "file:///" + modelData
                    cursor: prow.activeFocus && prow.cursor === index + 3
                    current: prow.selected === modelData
                    onHovered: { prow.forceActiveFocus(); prow.cursor = index + 3 }
                    onPicked:  { prow.forceActiveFocus(); prow.cursor = index + 3; dlg._preview(modelData, prow.lightTheme) }
                }
            }
        }
        Keys.onLeftPressed:  function(e) { _step(-1); e.accepted = true }
        Keys.onRightPressed: function(e) { _step(1); e.accepted = true }
        Keys.onUpPressed:    function(e) { if (above) above.forceActiveFocus(); e.accepted = true }
        Keys.onDownPressed:  function(e) { if (below) below.forceActiveFocus(); e.accepted = true }
        Keys.onReturnPressed: accept()
        Keys.onEnterPressed:  accept()
    }

    // A labelled percentage slider.
    component PercentRow: RowLayout {
        id: row
        property alias slider: s
        property string label: ""
        signal stepUp()
        signal stepDown()
        spacing: dlg._px(14)
        Layout.fillWidth: true

        ColumnLayout {
            spacing: 0
            Layout.preferredWidth: dlg._px(112)
            Label {
                text: row.label
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                font.bold: true
                color: s.enabled ? Theme.text : Theme.text3
            }
        }
        Item {
            Layout.fillWidth: true
            implicitHeight: dlg._px(36)
            FocusGlow {
                anchors.fill: parent; anchors.margins: -2
                radius: dlg._px(6)
                visible: s.activeFocus
            }
            ThemedSlider {
                id: s
                anchors.fill: parent
                stepSize: 1
                snapMode: Slider.SnapAlways
                onMoved: commitTimer.restart()
                Keys.onUpPressed: function(e) { row.stepUp(); e.accepted = true }
                Keys.onDownPressed: function(e) { row.stepDown(); e.accepted = true }
            }
        }
        Label {
            Layout.preferredWidth: dlg._px(44)
            horizontalAlignment: Text.AlignRight
            text: s.enabled ? Math.round(s.value) + "%" : "—"
            font.family: Theme.family
            font.pixelSize: Theme.pxSmall
            font.bold: true
            color: s.enabled ? Theme.text : Theme.text3
        }
    }

    // The last picture row: Light's while the themes are apart.
    readonly property var _lastRow: dlg._shared ? darkRow : lightRow

    contentItem: ColumnLayout {
        // 14 (10/12/2026, was 18): with a row per theme the popup has to fit between the tile's top
        // and the dock; the cursor's ring still clears every neighbour (it stands ~10 off a tile).
        spacing: dlg._px(14)

        // X clears the picture, from anywhere in the popup: the rows leave every other key to
        // their parent. Here and not on the Popup, which is not an Item and takes no Keys.
        // B is Esc, handled by closePolicy.
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Menu || event.key === Qt.Key_X || event.key === Qt.Key_Delete) {
                dlg._clear(); event.accepted = true
            }
        }

        Label {
            // The host is the one in the dock under it.
            text: qsTr("Background")
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            elide: Text.ElideRight
            Layout.fillWidth: true
        }

        // ── The last game on Home, or the background only (9.2.0, issue #60) ─
        RowLayout {
            spacing: dlg._px(10)
            Layout.fillWidth: true
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Last played")
                    font.family: Theme.family
                    font.pixelSize: Theme.pxBody
                    font.bold: true
                    color: Theme.text
                }
                Label {
                    Layout.fillWidth: true
                    text: dlg._lastPlayed ? qsTr("Your last game and Play · this host")
                                          : qsTr("No last game · this host")
                    font.family: Theme.family
                    font.pixelSize: Theme.pxCaption
                    color: Theme.text2
                }
            }
            OnOffSelector {
                id: lastPlayedSelector
                checked: dlg._lastPlayed
                onToggled: function(v) { dlg._setLastPlayed(v) }
                Keys.onUpPressed: function(e) { e.accepted = true }
                Keys.onDownPressed: function(e) { sharedSelector.forceActiveFocus(); e.accepted = true }
            }
        }

        // ── One background for both themes, or one each (10/12/2026) ─────────
        RowLayout {
            spacing: dlg._px(10)
            Layout.fillWidth: true
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Same in Light and Dark")
                    font.family: Theme.family
                    font.pixelSize: Theme.pxBody
                    font.bold: true
                    color: Theme.text
                }
                Label {
                    Layout.fillWidth: true
                    text: dlg._shared ? qsTr("One background for both themes") : qsTr("Each theme has its own")
                    font.family: Theme.family
                    font.pixelSize: Theme.pxCaption
                    color: Theme.text2
                }
            }
            OnOffSelector {
                id: sharedSelector
                checked: dlg._shared
                onToggled: function(v) { dlg._setShared(v) }
                Keys.onUpPressed: function(e) { lastPlayedSelector.forceActiveFocus(); e.accepted = true }
                Keys.onDownPressed: function(e) { darkRow.forceActiveFocus(); e.accepted = true }
            }
        }

        // ── PICTURE: one row, or one per theme ──────────────────────────────
        ColumnLayout {
            spacing: Math.round(14 * Theme.k)
            SectionTitle { text: dlg._shared ? qsTr("Picture") : qsTr("Dark theme") }
            PictureRow {
                id: darkRow
                lightTheme: false
                selected: dlg._selDark
                above: sharedSelector
                below: dlg._shared ? (dimRow.slider.enabled ? dimRow.slider : colourSelector) : lightRow
            }
        }
        ColumnLayout {
            visible: !dlg._shared
            spacing: Math.round(14 * Theme.k)
            SectionTitle { text: qsTr("Light theme") }
            PictureRow {
                id: lightRow
                lightTheme: true
                selected: dlg._selLight
                above: darkRow
                below: dimRow.slider.enabled ? dimRow.slider : colourSelector
            }
        }

        // ── How dark the picture is on Home (9.0.0), one for both themes ────
        PercentRow {
            id: dimRow
            label: qsTr("Darkness")
            // A picture's: Nebbia is not darkened.
            // "@game" with Last played off is the colour too (9.2.0).
            slider.enabled: dlg._shownAs(dlg._selDark) !== ""
                            || (!dlg._shared && dlg._shownAs(dlg._selLight) !== "")
            onStepUp: dlg._lastRow.forceActiveFocus()
            onStepDown: colourSelector.forceActiveFocus()
        }

        // ── The colour without a picture (9.0.0; in Settings → Interface until 26/11/2026) ──
        RowLayout {
            spacing: dlg._px(10)
            Layout.fillWidth: true
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Background colour")
                    font.family: Theme.family
                    font.pixelSize: Theme.pxBody
                    font.bold: true
                    color: Theme.text
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Without a picture · every host · this theme")
                    font.family: Theme.family
                    font.pixelSize: Theme.pxCaption
                    color: Theme.text2
                }
            }
            PillButton {
                visible: Theme.homeColorCustom
                swatch: Theme.homeColor
                chevron: true
                activeFocusOnTab: false
                text: {
                    var n = Theme.accentName(Theme.homeColor)
                    return n.length > 0 ? n : Theme.homeColor.toString().toUpperCase()
                }
                onClicked: colourDialog.open()
            }
            SegmentedSelector {
                id: colourSelector
                labels: [qsTr("Accent"), qsTr("Custom")]
                Binding on currentIndex { value: Theme.homeColorCustom ? 1 : 0 }
                onActivated: function(idx) {
                    if (idx === 0) Theme.clearHomeColor()
                    else           colourDialog.open()
                }
                Keys.onUpPressed: function(e) {
                    if (dimRow.slider.enabled) dimRow.slider.forceActiveFocus()
                    else dlg._lastRow.forceActiveFocus()
                    e.accepted = true
                }
                Keys.onDownPressed: function(e) { e.accepted = true }
                Keys.onReturnPressed: function(e) { if (currentIndex === 1) colourDialog.open(); e.accepted = true }
                Keys.onEnterPressed: function(e) { if (currentIndex === 1) colourDialog.open(); e.accepted = true }
            }
        }
    }

    // Custom: the palette, over this popup. It takes the status bar while it is open; this popup
    // takes it back, and the focus goes back to the row, when it closes (onClosed, §93.13).
    AccentPaletteDialog {
        id: colourDialog
        target: "home"
        appShell: dlg.appShell
        // This panel steps back while the palette is open (S5, Marcello 01/12/2026): both are
        // glass, and its words read through the palette. It comes back when the palette closes.
        onAboutToShow: panelFade.to = 0, panelFade.restart()
        onAboutToHide: panelFade.to = 1, panelFade.restart()
        onClosed: {
            colourSelector.currentIndex = Theme.homeColorCustom ? 1 : 0
            if (dlg.opened) {
                if (dlg.appShell) dlg.appShell.takeOverBar(dlg)
                colourSelector.forceActiveFocus()
            }
        }
    }

    NumberAnimation {
        id: panelFade
        target: dlg; property: "opacity"
        duration: Theme.reduceAnimations ? 0 : Theme.motionFast
        easing.type: Easing.OutCubic
    }

    Binding { target: dimRow.slider; property: "from"; value: 0 }
    Binding { target: dimRow.slider; property: "to"; value: dlg.dimMax }

    FileDialog {
        id: fileDialog
        title: qsTr("Pick a background for %1").arg(dlg.hostName)
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.bmp *.webp)")]
        onAccepted: {
            // The dialog hands back a URL; the stage's Image wants a plain path.
            var p = selectedFile.toString().replace(/^file:\/{3}/, "")
            // Shown at once among the recent ones, so the pad can move off it and back.
            var r = [p]
            for (var i = 0; i < dlg._recent.length && r.length < 3; i++)
                if (dlg._recent[i] !== p) r.push(dlg._recent[i])
            dlg._recent = r
            var row = dlg._fileForLight && !dlg._shared ? lightRow : darkRow
            row.forceActiveFocus()
            row.cursor = 2
            // Picked in the file dialog is picked: it goes on the card at once.
            dlg._preview(p, row.lightTheme)
        }
    }
}
