import QtQuick
import QtQuick.Controls
import QtQuick.Window

import Theme 1.0
import StreamingPreferences 1.0

/*
 * ── The host's profiles, as a page (9.0.0) ───────────────────────────────────────────────────
 *
 * A page of AppShell (page 5), opened from Home's Profiles and left with B. It stands on Settings'
 * animated floor (25/11/2026), in the theme's glass and words.
 *
 * S30 (04/12/2026, variant C «Elenco, poi foglio» of docs/mockups/serie/profili, Marcello): drawn as
 * the game's page is (S26) — Settings' rows in a card — where it was a row of cards over tiles.
 *   • on the left, where the game has its cover: the order (A-Z · Created · Custom), then the list —
 *     Global, the profiles, + Add a profile. The one in use has the accent's dot, a profile with
 *     values of its own says how many. The list holds a dozen profiles and scrolls past that.
 *   • on the right, the card of the profile under the cursor: Settings' rows, the same names,
 *     selectors and slider. A profile's own value says Global's under the row's name («Global:
 *     4K»); on Global the line says how many profiles change it. Global's values ARE Settings'.
 *
 * Two levels (Marcello, 04/12): the focus starts on the list (on the profile in use, G1 «Fuoco»).
 *   List   ↑↓ (and LT/RT) the cursor · A uses the profile (on + Add, adds one) · ▶ opens its
 *          settings · X its menu, Rename · Remove… · Start the order · RS picks it up in Custom
 *          (↑↓ carry it, A or RS put it down, B puts it back)
 *   Sheet  ↑↓ the rows, ◀▶ the value (the row's control) · X the row back to Global · Y Reset all
 *          · LT/RT the profile before / after, staying here · B back to the list
 *
 * ⚠️ The write paths are HostProfilesDialog's, moved as they were: _writeGlobal mirrors Settings'
 * rows, _writeProfile carries the VRR rate along. The rows' logic is OverrideLogic's. ⚠️ The host
 * by uuid, its row read back (§80.2); profiles by their creation number, which survives a re-sort.
 */
FocusScope {
    id: page
    anchors.fill: parent
    focus: true

    // ── Set by AppShell ──
    property var appShell: null
    property var computerModel: null
    property string hostUuid: ""
    property string hostName: ""
    readonly property int pcIndex: computerModel && computerModel.layoutRevision >= 0 && hostUuid !== ""
                                   ? computerModel.indexOfUuid(hostUuid) : -1

    readonly property int _maxNameLen: 20     // HostProfileManager::kMaxNameLen (8.8.3, #54)

    // ── What the host holds ──
    property int  profileCount: 0
    property int  sortMode: 1                 // HostProfileManager::SortMode — 0 A–Z, 1 Created, 2 Custom
    property int  activeSlot: -1              // -1 = Global
    property var  _info: ({})                 // created → { slot, name, n, ov }
    property var  _orderCreated: []           // the profiles as shown, by creation number
    property var  _base: ({})                 // Global, as values (ComputerModel.globalValues)
    property var  _counts: ({})               // key → how many profiles change it
    readonly property var _sortNames: [qsTr("A-Z"), qsTr("Created"), qsTr("Custom")]

    readonly property var _sections: [
        { title: qsTr("Stream"),      keys: ["resolution", "fps", "codec", "hdr", "yuv444", "bitrate"] },
        { title: qsTr("Display"),     keys: ["displaymode", "vsync", "framepacing", "fractionalvsync", "vrr"] },
        { title: qsTr("Audio"),       keys: ["audio"] },
        { title: qsTr("Network"),     keys: ["matchlink"] },
        { title: qsTr("StreamTweak"), keys: ["waitgame"] }
    ]
    readonly property var _keys: {
        var out = []
        for (var s = 0; s < _sections.length; s++) out = out.concat(_sections[s].keys)
        return out
    }
    // The section a key opens, or "" when it is not the first of its section.
    readonly property var _sectionAt: {
        var m = {}
        for (var s = 0; s < _sections.length; s++) m[_sections[s].keys[0]] = _sections[s].title
        return m
    }

    // ── The cursor ──
    // The list: 0 Global · 1..n the profiles in order · n+1 + Add a profile.
    property string zone: "list"              // list · sheet
    property int card: 0
    property int idx: 0
    readonly property int _addCard: profileCount + 1
    function _createdAt(c) { return (c >= 1 && c <= profileCount) ? _orderCreated[c - 1] : -1 }
    function _slotAt(c) { var cr = _createdAt(c); return cr >= 0 && _info[cr] ? _info[cr].slot : -1 }
    // What the sheet shows: the profile under the cursor (Global when it is on + Add).
    readonly property int shownSlot: card >= 1 && card <= profileCount ? _slotAt(card) : -1
    readonly property bool _onProfile: card >= 1 && card <= profileCount
    readonly property var _own: shownSlot >= 0 && _info[_createdAt(card)] ? _info[_createdAt(card)].ov : ({})
    readonly property string _shownName: shownSlot < 0 ? qsTr("Global")
                                         : (_info[_createdAt(card)] ? _info[_createdAt(card)].name : "")
    readonly property string _curKey: _keys.length ? _keys[Math.max(0, Math.min(idx, _keys.length - 1))] : ""
    readonly property bool _curOwn: shownSlot >= 0 && _curKey !== "" && logic._get(_own, _curKey) !== undefined

    property int  _movingCreated: -1
    property int  _movingFrom: -1
    readonly property bool _moving: _movingCreated >= 0

    function _changes(m) { var n = 0; for (var k in m) if (k !== "height") n++; return n }

    // ── Reading the host ──
    function reload() {
        if (!computerModel || pcIndex < 0) return
        profileCount = computerModel.hostProfileCount(pcIndex)
        sortMode = computerModel.hostProfileSortMode(pcIndex)
        activeSlot = computerModel.hostActiveProfile(pcIndex)
        var info = {}, counts = {}
        for (var s = 0; s < profileCount; s++) {
            var c = computerModel.hostProfileCreated(pcIndex, s)
            var m = computerModel.hostProfileSettings(pcIndex, s)
            info[c] = { slot: s, name: computerModel.hostProfileName(pcIndex, s), n: _changes(m), ov: m }
            for (var k in m) {
                if (k === "height") continue
                var key = k === "width" ? "resolution" : k
                counts[key] = (counts[key] || 0) + 1
            }
        }
        var ord = computerModel.hostProfileOrder(pcIndex), oc = []
        for (var i = 0; i < ord.length; i++) oc.push(computerModel.hostProfileCreated(pcIndex, ord[i]))
        _info = info
        _orderCreated = oc
        _counts = counts
        _base = computerModel.globalValues()
    }
    function _cardOfCreated(created) {
        var p = _orderCreated.indexOf(created)
        return p >= 0 ? p + 1 : 0
    }
    function _activeCard() {
        if (activeSlot < 0) return 0
        for (var c in _info) if (_info[c].slot === activeSlot) return _cardOfCreated(parseInt(c))
        return 0
    }
    function opened() {
        reload()
        _movingCreated = -1
        _fpsBeforeVrr = null
        zone = "list"
        card = _activeCard()
        idx = 0
        page.forceActiveFocus()
        // Again once the page has slid in: AppShell gives the page the focus at the end of the move.
        focusLater.restart()
    }
    Timer { id: focusLater; interval: Theme.motionBase + 60; onTriggered: page._restoreFocus() }
    function backOut() {
        if (editMenu.opened) { editMenu.close(); return true }
        if (_moving) { drop(false); return true }
        if (zone === "sheet") { _toList(); return true }
        return false
    }

    // ── Zones ──
    function _toList() {
        zone = "list"
        page.forceActiveFocus()
    }
    function openSheet() {
        if (card === _addCard || _moving) return
        zone = "sheet"
        idx = 0
        rowsView.contentY = 0
        _focusRow()
    }
    function _focusRow() {
        if (zone !== "sheet") return
        var r = rowsRep.itemAt(idx)
        if (r && r.control) r.control.forceActiveFocus()
        else page.forceActiveFocus()
        if (r) _reveal(r)
    }
    function _restoreFocus() {
        if (zone === "sheet") _focusRow()
        else page.forceActiveFocus()
    }
    onIdxChanged: _focusRow()

    // ── The list's actions ──
    function useCard(c) {
        if (c === _addCard) { addProfile(); return }
        computerModel.setHostActiveProfile(pcIndex, c === 0 ? -1 : _slotAt(c))
        reload()
    }
    function addProfile() {
        var slot = computerModel.addHostProfile(pcIndex)
        if (slot < 0) return
        computerModel.setHostActiveProfile(pcIndex, slot)
        var cr = computerModel.hostProfileCreated(pcIndex, slot)
        reload()
        card = _cardOfCreated(cr)
    }
    function renameProfile() {
        var slot = _slotAt(card)
        if (slot < 0) return
        nameDialog.slot = slot
        nameDialog.created = _createdAt(card)
        nameDialog.initName = computerModel.hostProfileName(pcIndex, slot)
        nameDialog.maxLength = _maxNameLen
        nameDialog.open()
    }
    // For the capture tool only (S31): Rename on the profile under the cursor, without the X menu,
    // so no stray A can land on «Use».
    function devRename(unused) { if (_onProfile) renameProfile() }
    // For the capture tool only (S32): the two confirmations, marked _devOnly — accepting them removes
    // and resets nothing. «remove» on the profile under the cursor (in use or not, as it is), «reset».
    function devConfirmPreview(kind) {
        if (!_onProfile) return
        if (kind === "reset") { resetConfirm._devOnly = true; resetConfirm.open(); return }
        removeConfirm._devOnly = true
        askRemoveProfile()
    }
    function askRemoveProfile() {
        var slot = _slotAt(card)
        if (slot < 0) return
        removeConfirm.slot = slot
        removeConfirm.pcName = computerModel.hostProfileName(pcIndex, slot)
        removeConfirm.inUse = slot === activeSlot
        removeConfirm.open()
    }
    function removeProfile(slot) {
        var pos = card
        computerModel.removeHostProfile(pcIndex, slot)
        reload()
        card = Math.max(0, Math.min(pos, profileCount))
    }
    function setSort(mode) {
        var keep = _createdAt(card)
        computerModel.setHostProfileSortMode(pcIndex, mode)
        reload()
        if (keep >= 0) card = _cardOfCreated(keep)
    }
    function cycleSort() { setSort((sortMode + 1) % 3) }
    // Custom only (S21's rule): in the other orders RS does nothing and the bar does not offer it.
    readonly property bool _canMove: sortMode === 2 && profileCount > 1 && _onProfile
    function pick() {
        if (!_canMove) return
        _movingCreated = _createdAt(card)
        _movingFrom = _orderCreated.indexOf(_movingCreated)
    }
    // The profile moves for real at each step, so the list shows what B would undo.
    function _moveTo(to) {
        var from = _orderCreated.indexOf(_movingCreated)
        to = Math.max(0, Math.min(profileCount - 1, to))
        if (from < 0 || to === from) return
        computerModel.moveHostProfile(pcIndex, from, to)
        reload()
        card = to + 1
    }
    function drop(keep) {
        if (!_moving) return
        if (!keep) _moveTo(_movingFrom)
        var cr = _movingCreated
        _movingCreated = -1
        card = _cardOfCreated(cr)
    }
    // X on a profile: its two actions, in the menu Options uses (S27, 04/12/2026), beside the entry.
    function openEditMenu() {
        if (!_onProfile) return
        editMenu.hostName = _shownName
        editMenu.items = [ { kind: "rename", label: qsTr("Rename") },
                           { kind: "delete", label: qsTr("Remove…"), danger: true } ]
        editMenu.anchorItem = listRep.itemAt(card)
        editMenu.open()
    }

    // ── Writing what the rows ask (HostProfilesDialog's paths) ──
    function _defaultBitrate(w, h, fps) {
        return StreamingPreferences.videoCodecConfig === StreamingPreferences.VCC_FORCE_PYROWAVE
            ? StreamingPreferences.getDefaultPyroWaveBitrate(w, h, fps, StreamingPreferences.enableYUV444,
                                                             StreamingPreferences.enableHdr)
            : StreamingPreferences.getDefaultBitrate(w, h, fps, StreamingPreferences.enableYUV444)
    }
    function _autoBitrate() {
        if (StreamingPreferences.autoAdjustBitrate)
            StreamingPreferences.bitrateKbps = _defaultBitrate(StreamingPreferences.width, StreamingPreferences.height,
                                                               StreamingPreferences.fps)
    }
    function _setGlobalFps(f) {
        if (!f || StreamingPreferences.fps === f) return
        StreamingPreferences.fps = f
        _autoBitrate()
    }
    // Global: exactly what the rows of Settings do, side effects included — see SettingsScreen.qml.
    function _writeGlobal(key, v) {
        var P = StreamingPreferences
        switch (key) {
        case "resolution": P.width = v.w; P.height = v.h; _autoBitrate(); break
        case "fps": _setGlobalFps(v); break
        case "codec":
            var wasPyro = P.videoCodecConfig === P.VCC_FORCE_PYROWAVE
            P.videoCodecConfig = v
            var isPyro = v === P.VCC_FORCE_PYROWAVE, maxKbps = P.getMaxBitrate(v)
            if (isPyro !== wasPyro && P.autoAdjustBitrate) _autoBitrate()
            else if (P.bitrateKbps > maxKbps) P.bitrateKbps = maxKbps
            break
        case "hdr": P.enableHdr = v; if (P.videoCodecConfig === P.VCC_FORCE_PYROWAVE) _autoBitrate(); break
        case "yuv444": P.enableYUV444 = v; _autoBitrate(); break
        case "bitrate": P.bitrateKbps = v; P.autoAdjustBitrate = false; break
        case "displaymode": P.windowMode = v; break
        case "vsync": P.enableVsync = v; break
        case "framepacing": P.framePacingMode = v; break
        case "fractionalvsync": P.fractionalVsync = v; break
        case "vrr":
            P.enableVrr = v
            var rec = logic._vrrRec.fps || 0
            if (rec > 0) {
                if (v) {
                    if (P.fps !== rec) { P.fpsBeforeVrr = P.fps; _setGlobalFps(rec) }
                } else {
                    if (P.fps === rec && P.fpsBeforeVrr > 0) _setGlobalFps(P.fpsBeforeVrr)
                    P.fpsBeforeVrr = 0
                }
            }
            break
        case "audio": P.audioConfig = v; break
        case "matchlink": P.matchHostLinkSpeed = v; break
        case "waitgame": P.waitForGameOnScreen = v; break
        }
        P.save()
    }
    // A profile: its own map, rewritten whole. The VRR rate rides along as in Settings.
    property var _fpsBeforeVrr: null
    // ⚠️ The rate it remembers is the profile's on screen (26/11/2026): the page moves between
    // profiles without closing, and turning VRR off on another profile would have handed it this one's.
    onShownSlotChanged: _fpsBeforeVrr = null
    function _writeProfile(slot, key, v) {
        var m = {}
        for (var k in _own) m[k] = _own[k]
        if (key === "resolution") {
            if (v === undefined) { delete m.width; delete m.height }
            else { m.width = v.w; m.height = v.h }
        } else if (v === undefined) delete m[key]
        else m[key] = v
        if (key === "vrr") {
            var rec = logic._vrrRec.fps || 0
            var wasOn = logic.vrrOn
            var on = v !== undefined ? v : !!_base.vrr
            var fps = m.fps !== undefined ? m.fps : _base.fps
            if (rec > 0 && on && !wasOn && fps !== rec) {
                _fpsBeforeVrr = { had: m.fps !== undefined, v: m.fps }
                if (rec === _base.fps) delete m.fps; else m.fps = rec
            } else if (rec > 0 && !on && wasOn && fps === rec) {
                if (_fpsBeforeVrr && _fpsBeforeVrr.had) m.fps = _fpsBeforeVrr.v; else delete m.fps
                _fpsBeforeVrr = null
            }
        }
        computerModel.setHostProfileSettings(pcIndex, slot, m)
    }
    function applyChange(key, v) {
        var keep = card
        if (shownSlot < 0) _writeGlobal(key, v)
        else _writeProfile(shownSlot, key, v)
        reload()
        card = keep
    }
    function resetAll() {
        if (shownSlot < 0) return
        computerModel.setHostProfileSettings(pcIndex, shownSlot, {})
        _fpsBeforeVrr = null
        reload()
    }

    // The rows' logic, without its view.
    OverrideLogic {
        id: logic
        sections: page._sections
        base: page._base
        own: page._own
        isBase: page.shownSlot < 0
        baseName: qsTr("Global")
        // On Global, how many profiles change each setting.
        baseCaptions: {
            var out = {}
            for (var key in page._counts) {
                var n = page._counts[key]
                out[key] = n === 1 ? qsTr("1 profile changes it") : qsTr("%1 profiles change it").arg(n)
            }
            return out
        }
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

    // ↑↓ skip the rows a dependency has switched off (On with VRR…): they cannot take the focus,
    // and the cursor would vanish on them (S30, 04/12/2026). At the ends it stays put.
    function _step(dir) {
        for (var i = idx + dir; i >= 0 && i < _keys.length; i += dir)
            if (logic.rowEnabled(_keys[i])) { idx = i; return }
    }

    // ── Keys ──
    Keys.onPressed: function(e) {
        var k = e.key
        var A = k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Space
        e.accepted = true
        if (_moving) {
            var pos = _orderCreated.indexOf(_movingCreated)
            if (k === Qt.Key_Up || k === Qt.Key_F14 || k === Qt.Key_Q) _moveTo(pos - 1)
            else if (k === Qt.Key_Down || k === Qt.Key_F15 || k === Qt.Key_E) _moveTo(pos + 1)
            else if (A || k === Qt.Key_F19 || k === Qt.Key_M) drop(true)
            return
        }
        if (zone === "list") {
            if (k === Qt.Key_Up || k === Qt.Key_F14 || k === Qt.Key_Q) card = Math.max(0, card - 1)
            else if (k === Qt.Key_Down || k === Qt.Key_F15 || k === Qt.Key_E) card = Math.min(_addCard, card + 1)
            else if (k === Qt.Key_Right) openSheet()
            else if (A) useCard(card)
            else if ((k === Qt.Key_Menu || k === Qt.Key_X) && _onProfile) openEditMenu()
            else if (k === Qt.Key_F18 || k === Qt.Key_P) cycleSort()
            else if (k === Qt.Key_F19 || k === Qt.Key_M) pick()
            else if (k === Qt.Key_Hangup || k === Qt.Key_Y) {}       // never Settings from here
            else e.accepted = false
            return
        }
        // The sheet: what the row's control did not take.
        if (k === Qt.Key_Down) _step(1)
        else if (k === Qt.Key_Up) _step(-1)
        else if (k === Qt.Key_Menu || k === Qt.Key_X) { if (_curOwn) applyChange(_curKey, undefined) }
        else if (k === Qt.Key_Hangup || k === Qt.Key_Y) { if (shownSlot >= 0 && logic.changes > 0) resetConfirm.open() }
        else if (k === Qt.Key_F14 || k === Qt.Key_Q) { card = Math.max(0, card - 1); Qt.callLater(_focusRow) }
        else if (k === Qt.Key_F15 || k === Qt.Key_E) { card = Math.min(profileCount, card + 1); Qt.callLater(_focusRow) }
        else e.accepted = false
    }

    // ── The status bar's prompts (AppShell, page 5) ──
    readonly property var barHints: {
        if (_moving)
            return [ { btn: "", key: "", act: "▲ ▼  " + qsTr("Move"), kind: "none" },
                     { btn: "A", key: "Enter", act: qsTr("Put down"), kind: "profiles:drop" },
                     { btn: "B", key: "Esc", act: qsTr("Cancel"), kind: "back" } ]
        var h = []
        if (zone === "list") {
            if (card !== _addCard) h.push({ btn: "", key: "", act: "▶  " + qsTr("Open"), kind: "profiles:open" })
            if (card === _addCard) h.push({ btn: "A", key: "Enter", act: qsTr("Add"), kind: "profiles:use" })
            else if ((card === 0 && activeSlot >= 0) || (_onProfile && _slotAt(card) !== activeSlot))
                h.push({ btn: "A", key: "Enter", act: qsTr("Use"), kind: "profiles:use" })
            if (_onProfile) h.push({ btn: "X", key: "X", act: qsTr("Rename · Remove"), kind: "profiles:edit" })
            h.push({ btn: "START", key: "P", act: qsTr("Order: %1").arg(_sortNames[sortMode]), kind: "profiles:sort" })
            if (_canMove) h.push({ btn: "RS", key: "M", act: qsTr("Move"), kind: "profiles:move" })
        } else {
            if (_curKey !== "" && logic.rowEnabled(_curKey))
                h.push({ btn: "", key: "", act: "◀ ▶  " + (_curKey === "bitrate" ? qsTr("Adjust") : qsTr("Choose")), kind: "none" })
            if (_curOwn) h.push({ btn: "X", key: "X", act: qsTr("Use Global"), kind: "profiles:inherit" })
            if (shownSlot >= 0 && logic.changes > 0) h.push({ btn: "Y", key: "Y", act: qsTr("Reset all"), kind: "profiles:reset" })
        }
        h.push({ btn: "B", key: "Esc", act: qsTr("Back"), kind: "back" })
        return h
    }
    function barAction(kind) {
        switch (kind) {
        case "use":     useCard(card); break
        case "open":    openSheet(); break
        case "edit":    openEditMenu(); break
        case "move":    pick(); break
        case "drop":    drop(true); break
        case "sort":    cycleSort(); break
        case "inherit": if (_curOwn) applyChange(_curKey, undefined); break
        case "reset":   if (shownSlot >= 0 && logic.changes > 0) resetConfirm.open(); break
        }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // The page — the game's page's measures (S26): the column on the left, the card on the right.
    // ═════════════════════════════════════════════════════════════════════════
    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }
    readonly property int _top: _px(96)
    readonly property int _colW: Math.min(_px(300), Math.round(width * 0.2))

    Label {
        x: page._px(48)
        y: page._px(34)
        textFormat: Text.PlainText
        text: page.hostName + " · " + qsTr("Profiles")
        font.family: Theme.family
        font.pixelSize: Theme.pxH2
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase; font.letterSpacing: 2 * Theme.uiScale
        color: Theme.text
    }

    // The order, above the list (Start cycles it; a click picks one).
    SegmentedSelector {
        id: sortSel
        x: page._px(48)
        y: page._top
        labels: page._sortNames
        currentIndex: page.sortMode
        activeFocusOnTab: false
        onActivated: function(i) { page.setSort(i); page._restoreFocus() }
    }

    Flickable {
        id: listView
        x: page._px(48) - _pad
        y: sortSel.y + sortSel.height + page._px(16) - _pad
        readonly property int _pad: page._px(8)
        width: page._colW + 2 * _pad
        height: page.height - y - page._px(24)
        contentWidth: width
        contentHeight: listCol.height + 2 * _pad
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        Behavior on contentY { enabled: !Theme.reduceAnimations && !listView.moving; NumberAnimation { duration: Theme.motionBase; easing.type: Easing.OutCubic } }

        Column {
            id: listCol
            x: listView._pad; y: listView._pad
            width: page._colW
            spacing: page._px(6)
            Repeater {
                id: listRep
                model: page.profileCount + 2
                Item {
                    id: li
                    readonly property bool isAdd: index === page._addCard
                    readonly property int cr: page._createdAt(index)
                    readonly property var inf: cr >= 0 ? page._info[cr] : null
                    readonly property bool inUse: index === 0 ? page.activeSlot < 0
                                                              : (inf !== null && inf !== undefined && inf.slot === page.activeSlot)
                    readonly property bool cur: page.card === index
                    readonly property bool lifted: cur && page._moving
                    width: listCol.width
                    height: page._px(46)
                    onCurChanged: if (cur) page._revealListItem(li)

                    // G4: the cursor on the list is the focus; with the sheet open the profile is
                    // «selected»; the one in use has the accent's dot.
                    ReliefFill {
                        anchors.fill: parent
                        anchors.leftMargin: li.lifted ? page._px(12) : 0
                        anchors.rightMargin: li.lifted ? -page._px(12) : 0
                        radius: page._px(8)
                        visible: !li.isAdd || li.cur || liMouse.containsMouse
                        hot: li.cur && page.zone === "list"
                        selected: li.cur && page.zone === "sheet"
                        hovered: liMouse.containsMouse
                        Behavior on anchors.leftMargin { enabled: !Theme.reduceAnimations; NumberAnimation { duration: Theme.motionFast } }
                    }
                    Row {
                        x: page._px(14) + (li.lifted ? page._px(12) : 0)
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: page._px(8)
                        Rectangle {
                            visible: li.inUse
                            anchors.verticalCenter: parent.verticalCenter
                            width: page._px(8); height: width; radius: width / 2
                            color: Theme.accentFill
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, li.width - page._px(90))
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: li.isAdd ? "+ " + qsTr("Add a profile")
                                 : index === 0 ? qsTr("Global") : (li.inf ? li.inf.name : "")
                            font.family: Theme.family
                            font.pixelSize: Theme.pxBody
                            font.weight: li.cur && !li.isAdd ? Font.DemiBold : Font.Normal
                            color: li.isAdd ? Theme.text2 : Theme.text
                        }
                    }
                    Label {
                        visible: !li.isAdd && index > 0 && li.inf && li.inf.n > 0
                        anchors.right: parent.right
                        anchors.rightMargin: page._px(14) - (li.lifted ? page._px(12) : 0)
                        anchors.verticalCenter: parent.verticalCenter
                        text: li.inf ? qsTr("%1 own").arg(li.inf.n) : ""
                        font.family: Theme.family
                        font.pixelSize: Theme.pxSmall
                        color: Theme.text3
                    }
                    MouseArea {
                        id: liMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: function(mouse) {
                            if (page._moving) return
                            page.zone = "list"
                            page.forceActiveFocus()
                            // G1 D7: the right button is X.
                            if (mouse.button === Qt.RightButton) { page.card = index; page.openEditMenu(); return }
                            if (page.card === index || li.isAdd) page.useCard(index)
                            else page.card = index
                        }
                    }
                }
            }
        }
    }
    EdgeFade { view: listView }
    function _revealListItem(item) {
        var y = item.y + listCol.y
        var m = listView._pad
        if (y - m < listView.contentY) listView.contentY = Math.max(0, y - m)
        else if (y + item.height + m > listView.contentY + listView.height)
            listView.contentY = Math.min(Math.max(0, listView.contentHeight - listView.height), y + item.height + m - listView.height)
    }

    // ── The sheet: Settings' rows for the profile under the cursor ──
    Flickable {
        id: rowsView
        x: page._px(48) + page._colW + page._px(40)
        y: page._top
        readonly property int _barGap: page._px(20)
        width: page.width - x - page._px(48) + _barGap
        height: Math.min(sheetCard.height, page.height - y - page._px(24))
        contentWidth: width
        contentHeight: sheetCard.height
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        // The bar in a gutter of its own, right of the card (04/12/2026, Marcello: it ran over the
        // card's edge and across its rounded corner): the view is wider than the card by _barGap,
        // into the page's margin, and the card keeps its place — as Settings' cards do.
        ScrollBar.vertical: ThemedScrollBar { }

        Rectangle {
            id: sheetCard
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
                        readonly property string section: page._sectionAt[key] || ""
                        readonly property bool own: page.shownSlot >= 0 && logic._own(key)
                        readonly property bool on: logic.rowEnabled(key)
                        readonly property Item control: key === "bitrate" ? brSlider : sel
                        // The line under the name: the dependency; on Global, how many profiles change
                        // it; on a profile's own value, Global's.
                        readonly property string sub: {
                            var d = logic.rowDetail(key)
                            if (d.length > 0) return d
                            if (page.shownSlot < 0) return logic.baseCaptions[key] || ""
                            if (!own) return ""
                            var b = logic._get(page._base, key)
                            return b === undefined ? "" : qsTr("Global: %1").arg(logic.valueText(key, b))
                        }
                        readonly property int _headH: section.length > 0 ? page._px(index === 0 ? 34 : 46) : 0
                        width: rowsCol.width
                        height: _headH + (sub.length > 0 ? page._px(76) : page._px(58))

                        Label {
                            visible: row.section.length > 0
                            x: page._px(16)
                            y: row._headH - height - page._px(4)
                            text: row.section
                            font.family: Theme.family
                            font.pixelSize: Theme.pxSmall
                            font.weight: Font.DemiBold
                            font.capitalization: Font.AllUppercase; font.letterSpacing: Theme.uiScale
                            color: Theme.text2
                        }

                        Item {
                            id: rowBody
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: parent.height - row._headH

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
                                onActivated: function(i) { page.zone = "sheet"; page.idx = index; logic.pick(row.key, i) }
                                onActiveFocusChanged: if (activeFocus) { page.zone = "sheet"; page.idx = index }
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
                                onActiveFocusChanged: if (activeFocus) { page.zone = "sheet"; page.idx = index }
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
                                visible: index < page._keys.length - 1 && !(page._sectionAt[page._keys[index + 1]])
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
    }
    PadScroll { flick: rowsView }
    function _reveal(item) {
        var p = item.mapToItem(rowsView.contentItem, 0, 0)
        if (p.y < rowsView.contentY) rowsView.contentY = Math.max(0, p.y)
        else if (p.y + item.height > rowsView.contentY + rowsView.height)
            rowsView.contentY = Math.min(Math.max(0, rowsView.contentHeight - rowsView.height),
                                         p.y + item.height - rowsView.height)
    }

    // ── Menus and confirmations — each gives the keys back in onClosed ──
    HostOptionsDialog {
        id: editMenu
        appShell: page.appShell
        beside: true
        // The action runs once the menu has closed: a dialog opened while it is still leaving
        // would lose the focus to the page at the end of its exit (feedback: popup focus handover).
        property string _pending: ""
        onChosen: function(kind) { _pending = kind; close() }
        onClosed: {
            var p = _pending
            _pending = ""
            if (p === "rename") page.renameProfile()
            else if (p === "delete") page.askRemoveProfile()
            else page._restoreFocus()
        }
    }
    CustomResolutionDialog {
        id: resCustomDialog
        appShell: page.appShell
        onResolutionChosen: function(w, h) { logic._set("resolution", { w: w, h: h }) }
        onClosed: page._restoreFocus()
    }
    CustomFrameRateDialog {
        id: customFpsDialog
        appShell: page.appShell
        onFrameRateChosen: function(fps) { logic._set("fps", fps) }
        onClosed: page._restoreFocus()
    }
    ProfileNameDialog {
        id: nameDialog
        property int slot: -1
        property int created: -1
        appShell: page.appShell
        restoreFocus: false
        onNameChosen: function(name) {
            page.computerModel.setHostProfileName(page.pcIndex, slot, name)
            page.reload()
            // Alphabetical moves a renamed profile: the cursor goes with it.
            page.card = page._cardOfCreated(created)
        }
        onClosed: page._restoreFocus()
    }
    // S32 (04/12/2026): the confirmation of S13 — the action and the profile in the title, one
    // sentence on what follows, the verb in red, the focus on Cancel, A/B in the bar.
    NavigableMessageDialog {
        id: removeConfirm
        property int slot: -1
        property string pcName: ""
        property bool inUse: false
        property bool _devOnly: false
        headerText: qsTr("Remove %1").arg(String(pcName).replace(/</g, "‹"))
        // The profile in use: the host goes back to Global (HostProfileManager::remove, S32).
        text: inUse ? qsTr("%1 goes back to Global").arg(String(page.hostName).replace(/</g, "‹"))
                    : qsTr("Its settings go with it")
        standardButtons: Dialog.Ok | Dialog.Cancel
        acceptText: qsTr("Remove")
        affirmativeIsDanger: true
        appShell: page.appShell
        restoreFocus: false
        onAccepted: if (!_devOnly) page.removeProfile(slot)
        onClosed: { _devOnly = false; page._restoreFocus() }
    }
    NavigableMessageDialog {
        id: resetConfirm
        property bool _devOnly: false
        headerText: qsTr("Reset %1").arg(String(page._shownName).replace(/</g, "‹"))
        text: qsTr("Every setting goes back to Global")
        standardButtons: Dialog.Ok | Dialog.Cancel
        acceptText: qsTr("Reset all")
        affirmativeIsDanger: true
        appShell: page.appShell
        restoreFocus: false
        onAccepted: if (!_devOnly) page.resetAll()
        onClosed: { _devOnly = false; page._restoreFocus() }
    }
}
