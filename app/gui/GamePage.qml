import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Effects

import Theme 1.0
import GameArt 1.0

/*
 * ── The game's page (9.0.0) ────────────────────────────────────────────────────────────────────
 *
 * Per-game settings stopped being a popup (AppSettingsDialog, 4.0.0 → 8.8.0) and became a page of
 * AppShell (page 4), entered from the host page with View (G) and left with B.
 *
 * S26 (03/12/2026, variant C of docs/mockups/serie/pagina-gioco, Marcello): drawn as Settings is —
 * on the theme's floor, the cover and the game on the left («[store] · Last played … · … total»,
 * then «FOGGY · from Docked · N settings of its own»), a card of Settings' rows on the right: the
 * same names, selectors and slider. A game's own value says the profile's under the row's name
 * («Docked: PyroWave»). The tiles and their menu of choices are gone.
 *
 * Pad: ↑↓ the rows (skipping the ones a dependency has switched off), ◀▶ the value, X the row back
 * to the profile, Y Reset all, Start / P Reset stats, B back to the host page.
 *
 * ⚠️ The logic is OverrideLogic's (the 8.8.0 sheet's, without its rows), unchanged: inherited values,
 * «choosing the inherited value gives the row back», what depends on V-Sync and VRR. It is `logic`
 * here; the view is this page's. ⚠️ The game is held by its app id, not its row: a poll of the host
 * can move rows.
 */
FocusScope {
    id: page
    anchors.fill: parent
    focus: true

    // ── Set by AppShell ──
    property var appShell: null
    property var appModel: null
    property int appId: -1
    property string appName: ""
    property string cover: ""
    property string hostName: ""
    // The host's active profile, empty when none: what the tiles inherit from is named after it.
    property string activeProfileName: ""
    // The store the host says the game comes from (APPSTORES), for its logo on the line (S26).
    property string store: ""
    function _storeLogo(s) {
        var n = s === "Steam" ? "steam" : s === "Epic Games" ? "epic" : s === "GOG" ? "gog"
              : s === "Ubisoft Connect" ? "ubisoft" : s === "Xbox" ? "xbox"
              : s === "Battle.net" ? "battlenet" : s === "EA App" ? "ea" : ""
        return n ? "qrc:/res/store_" + n + (Theme.light ? "_dark" : "") + ".svg" : ""
    }

    readonly property string _baseName: activeProfileName.length > 0 ? activeProfileName : qsTr("Global")
    function _row() { return appModel ? appModel.indexOfAppId(appId) : -1 }

    // ── Values ──
    property var _base: ({})
    property var _own: ({})
    property var _playtime: ({})
    readonly property bool _hasPlaytime: _playtime.total !== undefined
    readonly property var _sections: [
        { title: qsTr("Stream"),      keys: ["resolution", "fps", "codec", "hdr", "yuv444", "bitrate"] },
        { title: qsTr("Display"),     keys: ["framepacing"] },
        { title: qsTr("Audio"),       keys: ["audio"] },
        { title: qsTr("StreamTweak"), keys: ["waitgame"] }
    ]

    function reload() {
        var i = _row()
        if (i < 0) return
        _base = appModel.inheritedValues()
        _own = appModel.getAppOverride(i)
        _playtime = appModel.playtimeFor(i)
    }
    function applyChange(key, v) {
        var i = _row()
        if (i < 0) return
        var m = {}
        for (var k in _own) m[k] = _own[k]
        if (key === "resolution") {
            if (v === undefined) { delete m.width; delete m.height }
            else { m.width = v.w; m.height = v.h }
        } else if (v === undefined) delete m[key]
        else m[key] = v
        appModel.setAppOverride(i, m)
        reload()
    }
    function resetAll() {
        var i = _row()
        if (i >= 0) appModel.clearAppOverride(i)
        reload()
    }
    function resetStats() {
        var i = _row()
        if (i >= 0) appModel.resetPlaytime(i)
        _playtime = i >= 0 ? appModel.playtimeFor(i) : ({})
    }

    // The sheet's logic, without its view.
    OverrideLogic {
        id: logic
        sections: page._sections
        base: page._base
        own: page._own
        baseName: page._baseName
        onChange: function(key, value) { page.applyChange(key, value) }
        onCustomRequested: function(key) {
            if (key === "resolution") {
                var r = logic.eff("resolution")
                resCustomDialog.initWidth = r ? r.w : 1920
                resCustomDialog.initHeight = r ? r.h : 1080
                resCustomDialog.open()
            } else {
                customFpsDialog.initFps = logic.eff("fps") || 60
                customFpsDialog.open()
            }
        }
    }

    // ── The cursor: one row of the card ──
    property int idx: 0
    readonly property string _curKey: _keys.length ? _keys[Math.max(0, Math.min(idx, _keys.length - 1))] : ""
    readonly property bool _curOwn: _curKey !== "" && logic._own(_curKey)
    readonly property var _keys: {
        var out = []
        for (var s = 0; s < _sections.length; s++) out = out.concat(_sections[s].keys)
        return out
    }

    function opened() {
        reload()
        idx = 0
        Qt.callLater(_focusRow)
        // Again once the page has slid in: AppShell gives the page the focus at the end of the move.
        focusLater.restart()
    }
    Timer { id: focusLater; interval: Theme.motionBase + 60; onTriggered: page._focusRow() }
    function backOut() { return false }
    function _focusRow() {
        var r = rowsRep.itemAt(idx)
        if (r && r.control) r.control.forceActiveFocus()
        else page.forceActiveFocus()
        if (r) _reveal(r)
    }
    onIdxChanged: _focusRow()

    // ↑↓ skip the rows a dependency has switched off (On with VRR…): they cannot take the focus,
    // and the cursor would vanish on them (S30, 04/12/2026). At the ends it stays put.
    function _step(dir) {
        for (var i = idx + dir; i >= 0 && i < _keys.length; i += dir)
            if (logic.rowEnabled(_keys[i])) { idx = i; return }
    }

    // Page keys: ↑↓ between the rows (◀▶ belong to the row's control), X the row back to the profile,
    // Y Reset all, Start / P Reset stats.
    Keys.onPressed: function(e) {
        var k = e.key
        if (k === Qt.Key_Down) { _step(1) }
        else if (k === Qt.Key_Up) { _step(-1) }
        else if (k === Qt.Key_Menu || k === Qt.Key_X) { if (_curOwn) applyChange(_curKey, undefined) }
        else if (k === Qt.Key_Hangup || k === Qt.Key_Y) { if (logic.changes > 0) resetConfirm.open() }
        else if (k === Qt.Key_F18 || k === Qt.Key_P) { if (_hasPlaytime) statsConfirm.open() }
        else return
        e.accepted = true
    }

    // ── The status bar's prompts (AppShell, page 4) ──
    readonly property var barHints: {
        var h = []
        if (_curKey !== "" && logic.rowEnabled(_curKey))
            h.push({ btn: "", key: "", act: "◀ ▶  " + (_curKey === "bitrate" ? qsTr("Adjust") : qsTr("Choose")), kind: "none" })
        if (_curOwn)
            h.push({ btn: "X", key: "X", act: qsTr("Use %1").arg(_baseName), kind: "game:inherit" })
        if (logic.changes > 0)
            h.push({ btn: "Y", key: "Y", act: qsTr("Reset all"), kind: "game:resetall" })
        if (_hasPlaytime)
            h.push({ btn: "START", key: "P", act: qsTr("Reset stats"), kind: "game:resetstats" })
        h.push({ btn: "B", key: "Esc", act: qsTr("Back"), kind: "back" })
        return h
    }
    function barAction(kind) {
        if (kind === "inherit" && _curOwn) applyChange(_curKey, undefined)
        else if (kind === "resetall" && logic.changes > 0) resetConfirm.open()
        else if (kind === "resetstats" && _hasPlaytime) statsConfirm.open()
    }

    // ═════════════════════════════════════════════════════════════════════════
    // The page — S26 (Marcello, 03/12/2026, variant C of docs/mockups/serie/pagina-gioco): on the
    // theme's floor as Settings; the cover and the game on the left, a card of Settings' rows on the
    // right — the same names, lines, selectors and slider as Settings. A game's own value says the
    // profile's under the row's name («Docked: PyroWave»), as Settings says «This display: …».
    // ═════════════════════════════════════════════════════════════════════════
    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }
    readonly property int _top: _px(96)
    readonly property int _coverW: Math.min(_px(300), Math.round(width * 0.2))

    Item {
        id: coverBox
        x: page._px(48); y: page._top
        width: page._coverW; height: Math.round(width * 1.5)
        Image {
            id: coverImg
            anchors.fill: parent
            source: page.cover
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            mipmap: true
            sourceSize.width: Math.round(width * 2 * Screen.devicePixelRatio)
            visible: false
            layer.enabled: true
        }
        Rectangle { id: coverMask; anchors.fill: parent; radius: page._px(12); visible: false; layer.enabled: true }
        MultiEffect {
            anchors.fill: parent
            visible: coverImg.status === Image.Ready
            source: coverImg
            maskEnabled: true; maskSource: coverMask
            maskThresholdMin: 0.5; maskSpreadAtMin: 1.0
        }
    }

    Column {
        x: coverBox.x; y: coverBox.y + coverBox.height + page._px(20)
        width: coverBox.width
        spacing: page._px(6)
        Label {
            width: parent.width
            textFormat: Text.PlainText
            text: page.appName
            wrapMode: Text.WordWrap
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
        }
        Row {
            spacing: page._px(8)
            Image {
                id: gpStore
                anchors.verticalCenter: parent.verticalCenter
                visible: source.toString().length > 0 && status === Image.Ready
                source: page._storeLogo(page.store)
                height: Math.round(gpLine.font.pixelSize * 1.15)
                width: height
                sourceSize.width: Math.round(width * 2 * Screen.devicePixelRatio)
                sourceSize.height: Math.round(height * 2 * Screen.devicePixelRatio)
                fillMode: Image.PreserveAspectFit
            }
            Label {
                visible: gpStore.visible
                anchors.verticalCenter: parent.verticalCenter
                text: "·"
                font.family: Theme.family; font.pixelSize: Theme.pxSmall
                color: Theme.text
            }
            Label {
                id: gpLine
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, coverBox.width - (gpStore.visible ? gpStore.width * 2 + page._px(16) : 0))
                wrapMode: Text.WordWrap
                font.family: Theme.family; font.pixelSize: Theme.pxSmall
                color: Theme.text
                text: {
                    var p = []
                    if (page._playtime.ago !== undefined && page._playtime.ago !== "")
                        p.push(qsTr("Last played %1").arg(page._playtime.ago))
                    if (page._playtime.total !== undefined) p.push(qsTr("%1 total").arg(page._playtime.total))
                    if (p.length === 0) p.push(qsTr("Never launched from this device"))
                    return p.join(" · ")
                }
            }
        }
        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            font.family: Theme.family; font.pixelSize: Theme.pxSmall
            color: Theme.text2
            text: {
                var n = logic.changes
                return page.hostName + " · " + qsTr("from %1").arg(page._baseName) + " · "
                     + (n === 0 ? qsTr("no settings of its own") : n === 1 ? qsTr("1 setting of its own")
                                                                           : qsTr("%1 settings of its own").arg(n))
            }
        }
    }

    Flickable {
        id: rowsView
        x: coverBox.x + coverBox.width + page._px(40)
        y: page._top
        readonly property int _barGap: page._px(20)
        width: page.width - x - page._px(48) + _barGap
        height: Math.min(card.height, page.height - y - page._px(24))
        contentWidth: width
        contentHeight: card.height
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        // The bar in a gutter of its own, right of the card (04/12/2026, Marcello: it ran over the
        // card's edge and across its rounded corner): the view is wider than the card by _barGap,
        // into the page's margin, and the card keeps its place — as Settings' cards do.
        ScrollBar.vertical: ThemedScrollBar { }

        Rectangle {
            id: card
            width: rowsView.width - rowsView._barGap
            height: rowsCol.implicitHeight + page._px(8)
            color: "transparent"
            radius: page._px(8)
            SettingsCardGlass {}
            Column {
                id: rowsCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: page._px(4)
                Repeater {
                    id: rowsRep
                    model: page._keys
                    Item {
                        id: row
                        readonly property string key: modelData
                        readonly property bool own: logic._own(key)
                        readonly property bool on: logic.rowEnabled(key)
                        readonly property Item control: key === "bitrate" ? brSlider : sel
                        // What the line under the name says: the dependency, or the profile's value.
                        readonly property string sub: {
                            var d = logic.rowDetail(key)
                            if (d.length > 0) return d
                            if (!own) return ""
                            var b = logic._get(page._base, key)
                            return b === undefined ? "" : qsTr("%1: %2").arg(page._baseName).arg(logic.valueText(key, b))
                        }
                        width: rowsCol.width
                        height: sub.length > 0 ? page._px(76) : page._px(58)

                        Column {
                            anchors.left: parent.left
                            anchors.leftMargin: page._px(16)
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: page._px(3)
                            Label {
                                text: logic.labels[row.key]
                                font.family: Theme.family; font.pixelSize: Theme.pxBody; font.bold: true
                                color: Theme.text
                                opacity: row.on ? 1 : 0.5
                            }
                            Label {
                                visible: row.sub.length > 0
                                text: row.sub
                                font.family: Theme.family; font.pixelSize: Theme.pxSmall
                                color: Theme.text2
                            }
                        }

                        SegmentedSelector {
                            id: sel
                            visible: row.key !== "bitrate"
                            enabled: row.on
                            opacity: enabled ? 1 : 0.4
                            anchors.right: parent.right
                            anchors.rightMargin: page._px(16)
                            anchors.verticalCenter: parent.verticalCenter
                            labels: row.key === "bitrate" ? [] : logic.shownLabels(row.key)
                            Binding on currentIndex {
                                value: row.key === "bitrate" ? -1
                                       : logic.indexOf(row.key, logic.eff(row.key), logic.choices(row.key))
                            }
                            onActivated: function(i) { page.idx = index; logic.pick(row.key, i) }
                            onActiveFocusChanged: if (activeFocus) page.idx = index
                        }

                        Label {
                            id: brValue
                            visible: row.key === "bitrate"
                            anchors.right: parent.right
                            anchors.rightMargin: page._px(16)
                            anchors.verticalCenter: parent.verticalCenter
                            text: logic._mbps(brSlider.value)
                            font.family: Theme.family; font.pixelSize: Theme.pxSmall; font.bold: true
                            color: Theme.inkText
                        }
                        ThemedSlider {
                            id: brSlider
                            visible: row.key === "bitrate"
                            enabled: visible && row.on
                            anchors.right: brValue.left
                            anchors.rightMargin: page._px(12)
                            anchors.verticalCenter: parent.verticalCenter
                            width: page._px(240)
                            from: logic.brFrom
                            to: logic.brTo
                            stepSize: logic.brStep
                            snapMode: Slider.SnapAlways
                            value: row.key === "bitrate" ? (logic.eff("bitrate") || logic.brFrom) : 0
                            onMoved: brSave.restart()
                            onActiveFocusChanged: if (activeFocus) page.idx = index
                            Keys.onLeftPressed: function(e) { decrease(); brSave.restart(); e.accepted = true }
                            Keys.onRightPressed: function(e) { increase(); brSave.restart(); e.accepted = true }
                            // Written once the slider stops: every step of a drag would be a write.
                            Timer { id: brSave; interval: 400; onTriggered: logic._set("bitrate", brSlider.value) }
                        }
                        FocusGlow {
                            anchors.fill: brSlider
                            anchors.margins: -page._px(6)
                            visible: brSlider.visible && brSlider.activeFocus
                            radius: page._px(8)
                        }

                        Rectangle {
                            visible: index < page._keys.length - 1
                            anchors.bottom: parent.bottom
                            anchors.left: parent.left; anchors.leftMargin: page._px(16)
                            anchors.right: parent.right; anchors.rightMargin: page._px(16)
                            height: 1
                            color: Theme.line
                        }
                    }
                }
            }
        }
    }
    function _reveal(item) {
        var p = item.mapToItem(rowsView.contentItem, 0, 0)
        if (p.y < rowsView.contentY) rowsView.contentY = Math.max(0, p.y)
        else if (p.y + item.height > rowsView.contentY + rowsView.height)
            rowsView.contentY = Math.min(Math.max(0, rowsView.contentHeight - rowsView.height),
                                         p.y + item.height - rowsView.height)
    }

    // For the capture tool only (S28): the custom resolution / frame rate popups, in the pad's way
    // («respad», «fpspad») or the mouse's («res», «fps»), marked devOnly — applying writes nothing.
    function devCustomPreview(kind) {
        var pad = kind.indexOf("pad") > 0
        if (kind.indexOf("res") === 0) { resCustomDialog.initWidth = 2560; resCustomDialog.initHeight = 1600; resCustomDialog.devOpen(pad) }
        else { customFpsDialog.initFps = 165; customFpsDialog.devOpen(pad) }
    }

    // ── Dialogs ──
    CustomResolutionDialog {
        id: resCustomDialog
        appShell: page.appShell
        onResolutionChosen: function(w, h) { logic._set("resolution", { w: w, h: h }) }
        onClosed: page._focusRow()
    }
    CustomFrameRateDialog {
        id: customFpsDialog
        appShell: page.appShell
        onFrameRateChosen: function(fps) { logic._set("fps", fps) }
        onClosed: page._focusRow()
    }
    NavigableMessageDialog {
        id: resetConfirm
        headerText: qsTr("Reset %1").arg(String(page.appName).replace(/</g, "‹"))
        text: qsTr("Every setting goes back to %1").arg(page._baseName)
        standardButtons: Dialog.Ok | Dialog.Cancel
        acceptText: qsTr("Reset all")
        affirmativeIsDanger: true
        appShell: page.appShell
        restoreFocus: false
        onAccepted: page.resetAll()
        onClosed: page._focusRow()
    }
    NavigableMessageDialog {
        id: statsConfirm
        headerText: qsTr("Reset stats of %1").arg(String(page.appName).replace(/</g, "‹"))
        text: qsTr("Play time and sessions on this device are cleared")
        standardButtons: Dialog.Ok | Dialog.Cancel
        acceptText: qsTr("Reset stats")
        affirmativeIsDanger: true
        appShell: page.appShell
        restoreFocus: false
        onAccepted: page.resetStats()
        onClosed: page._focusRow()
    }
}
