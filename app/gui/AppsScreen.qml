import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Effects

import AppModel 1.0
import Theme 1.0
import ComputerManager 1.0
import StreamingPreferences 1.0
import SdlGamepadKeyNavigation 1.0
import WindowMove 1.0
import InputHints 1.0
import GameArt 1.0

/*
 * ── The host page (9.0.0, plan phase 5: «Mensola» and «Muro») ────────────────────────────────
 *
 * docs/mockups/vetro/HostMensolaMockup.qml and HostGrigliaMockup.qml (variant C, «Muro»); the
 * pad's grammar is the plan's §9.2, NOT the mockups' (they still show Y = Customize, View =
 * Search, LB/RB = order).
 *
 * The page stands on the focused game's wallpaper (GameBackdrop: wallpaper → blurred cover →
 * the host's picture → Nebbia). Two views, switched with the left stick (V) or Settings →
 * Interface → Library layout:
 *
 *   • SHELF (Mensola, the default): the focused game's logo — or its name — facts, chips and
 *     buttons at the top left; below, GAMES and APPS as two rows of covers straight on the
 *     wallpaper. LB/RB walk the ring Search · GAMES · APPS (jumping between the rows); Start
 *     cycles the focused row's order (A-Z · Custom · Last launched, per section and per host);
 *     the right stick (M) PICKS UP the entry: ↑↓ carry it to the other row, ←→ move it along
 *     the row (Custom only), A puts it down, B puts everything back.
 *   • GRID (Muro): covers only, edge to edge, GAMES and APPS as tabs as in 8.8.4 (LB/RB), the
 *     order on Start; the right stick moves the entry to the other tab at once and the page
 *     follows it (8.8.4's moveFocused). Name under the focused cover, Play in the status bar.
 *
 * Both: A plays / resumes / opens, View (G) per-game settings, X stops the game in progress,
 * Y Settings, LT/RT the profile, B back (closing the search first).
 *
 * ⚠️ What 8.8.4 did and this keeps, unchanged in substance (read the 8.8.4 file in git for the
 * long stories): launches built on the page, never in a delegate (a delegate's context dies
 * with it — the 12/08 hang); a new launch through the lock check (#35); quit-and-launch with
 * the next entry found again by id (6.3.1); the host's 410 notices (5.9.0); the cursor put back
 * on what was played, by name; computerLost deferred while a launch screen is up.
 *
 * ⚠️ Three models, one per list: GAMES, APPS and the search ("all" + the typed words). A move
 * between the rows changes the store; the other model re-reads it with reload().
 *
 * Root is a FocusScope — required for activeFocus to reach the rows from the Loader above.
 */
FocusScope {
    id: appsRoot
    anchors.fill: parent
    focus: true

    // ── Properties pushed in by AppShell ─────────────────────────────────────
    property var    appShell: null
    property bool   showHiddenGames
    property var    hostComputerModel: null
    // The host by uuid, its row read back from it (6.3.1) — rows move with the host list.
    property string hostUuid: ""
    readonly property int computerIndex: (hostComputerModel && hostComputerModel.layoutRevision >= 0
                                          && hostUuid !== "")
                                         ? hostComputerModel.indexOfUuid(hostUuid) : -1
    property string hostName:    ""
    property string hostGpu:     ""
    property bool   isTailscaleClone: false
    property string hostNicSpeed: ""
    property string hostProfileName: ""
    property int    hostProfileSlot: -1
    property int    hostProfileCount: 0
    readonly property bool _hasProfiles: hostProfileCount >= 1
    property var hostOverride: ({})

    readonly property int  _effW:       (hostOverride && hostOverride.width   !== undefined) ? hostOverride.width   : StreamingPreferences.width
    readonly property int  _effH:       (hostOverride && hostOverride.height  !== undefined) ? hostOverride.height  : StreamingPreferences.height
    readonly property int  _effFps:     (hostOverride && hostOverride.fps     !== undefined) ? hostOverride.fps     : StreamingPreferences.fps
    readonly property int  _effBitrate: (hostOverride && hostOverride.bitrate !== undefined) ? hostOverride.bitrate : StreamingPreferences.bitrateKbps
    readonly property bool _effHdr:     (hostOverride && hostOverride.hdr     !== undefined) ? hostOverride.hdr     : StreamingPreferences.enableHdr
    readonly property int  _effCodec:   (hostOverride && hostOverride.codec   !== undefined) ? hostOverride.codec   : StreamingPreferences.videoCodecConfig
    readonly property int  _effAudio:   (hostOverride && hostOverride.audio   !== undefined) ? hostOverride.audio   : StreamingPreferences.audioConfig

    function _codecLabel(c) { return c === 1 ? "H.264" : c === 2 ? "HEVC" : c === 4 ? "AV1" : c === 5 ? "PyroWave" : qsTr("Auto codec") }
    function _audioLabel(a) { return a === 1 ? "5.1" : a === 2 ? "7.1" : qsTr("Stereo") }
    function _resLabel() {
        var w = _effW, h = _effH
        if (w === 3840 && h === 2160) return "4K"
        if (w === 2560 && h === 1440) return "1440p"
        if (w === 1920 && h === 1080) return "1080p"
        if (w === 1280 && h === 720)  return "720p"
        return w + "×" + h
    }

    // ── Scale ────────────────────────────────────────────────────────────────
    // The mockups' 1920 × 1080 units, so their measures are used as they are: one unit is one
    // pixel at 1080p, more or less with the window, times the user's Interface scale (§9.6
    // rule 8: nothing fixed — the rows run the window's width, the Grid's columns follow it).
    // ⚠️ Proportional, no ceiling (28/11/2026): this page is a COMPOSITION in the units of the 1920 x
    // 1080 mockup — a block hung from the top, rows stood on the bottom — and it only holds if all
    // of it grows with the window. The «one ruler» of 26/11 (Theme.uiScale, capped at 1.6) shrank it
    // on a 4K window and left empty bands between the parts (Marcello's captures of 28/11).
    readonly property real _k: Theme.k      // the one scale of the grammar (G5 D1)
    function _m(n) { return Math.round(n * _k) }

    // ═════════════════════════════════════════════════════════════════════════
    // The three models
    // ═════════════════════════════════════════════════════════════════════════
    // Built for the host, not for its row (6.3.1): row 0 until the host is known, then again
    // for the real one — AppShell sets hostUuid after loading the page.
    function _createModel(cat) {
        var row = hostUuid !== "" && hostComputerModel ? hostComputerModel.indexOfUuid(hostUuid) : 0
        var m = Qt.createQmlObject('import AppModel 1.0; AppModel {}', appsRoot, '')
        m.initialize(ComputerManager, Math.max(0, row), showHiddenGames)
        m.category = cat
        return m
    }
    property AppModel gamesModel: _createModel("games")
    property AppModel appsModel: _createModel("apps")
    property AppModel searchModel: _createModel("all")
    onGamesModelChanged: Qt.callLater(_open)

    property var storeMap: ({})

    // ═════════════════════════════════════════════════════════════════════════
    // Where the focus is
    // ═════════════════════════════════════════════════════════════════════════
    readonly property bool gridLayout: Theme.libraryGrid
    // The row with the focus (Shelf) or the tab (Grid).
    property string section: "games"
    property bool searching: false
    // The list the focus is in: everything acts on its current entry.
    readonly property Item appGrid: searching ? (gridLayout ? wall : resultsRow)
                                  : gridLayout ? wall : (section === "apps" ? appsRow : gamesRow)
    function _modelOf(s) { return s === "apps" ? appsModel : gamesModel }

    function focusLibrary() { if (appGrid) appGrid.forceActiveFocus() }

    // ── The entry in focus ───────────────────────────────────────────────────
    readonly property Item _cur: appGrid ? appGrid.currentItem : null
    readonly property string focusedAppName: _cur ? _cur._appName : ""
    readonly property string focusedBoxArt:  _cur ? _cur._boxArt : ""
    readonly property int    focusedAppId:   _cur ? _cur._appId : -1
    readonly property bool   focusedOverridden: _cur ? _cur._overridden === true : false
    readonly property bool   focusedIsApp:   _cur ? _cur._isApp === true : false
    readonly property string focusedControl: _cur ? _cur._control : ""
    readonly property bool   focusedMovable: _cur ? _cur._movable === true : false
    property bool focusedAppIsRunning: _cur ? _cur._running === true : false
    readonly property string focusedStore: focusedAppName.length > 0 ? (storeMap[focusedAppName] || "") : ""
    // Nothing on APPS carries hours (5.9.0): the running-game copy has the game's own title.
    readonly property string focusedPlaytime: _cur && !focusedIsApp ? _cur._playtime : ""
    readonly property string focusedAgo: _cur && !focusedIsApp ? _cur._ago : ""
    readonly property string focusedVerb:
        focusedAppIsRunning ? qsTr("Resume") : focusedIsApp ? qsTr("Open") : qsTr("Play")
    // A game, not Desktop or a host control: the only entries a wallpaper and a logo exist for.
    readonly property bool _focusedIsGame: focusedAppName !== "" && !focusedIsApp && focusedControl === ""

    readonly property var _sortNames: [qsTr("A-Z"), qsTr("Custom"), qsTr("Last launched")]
    function _sortName(m) { return m ? _sortNames[Math.max(0, Math.min(2, m.sortMode))] : "" }

    // ── Opening ──────────────────────────────────────────────────────────────
    /*
     * GAMES, or the row last chosen on this host (AppModel.savedTab — "all" from 6.x reads as
     * GAMES); APPS when this client still holds a Remote Monitor (the server then lists only
     * Resume and Disconnect Monitor) or when GAMES has nothing.
     */
    function _openingSection() {
        if (appsModel.remoteMonitorActive) return "apps"
        var saved = gamesModel.savedTab()
        var s = saved === "apps" ? "apps" : "games"
        if (_modelOf(s).rowCount() === 0 && _modelOf(s === "apps" ? "games" : "apps").rowCount() > 0)
            s = s === "apps" ? "games" : "apps"
        return s
    }
    property bool _opened: false
    function _open() {
        if (!gamesModel || !appsModel) return
        section = _openingSection()
        gamesRow.currentIndex = gamesRow.count > 0 ? 0 : -1
        appsRow.currentIndex = appsRow.count > 0 ? 0 : -1
        wall.currentIndex = wall.count > 0 ? 0 : -1
        // The two rows share one order (03/12/2026): a host stored with two takes GAMES' for APPS.
        if (appsModel.sortMode !== gamesModel.sortMode) appsModel.sortMode = gamesModel.sortMode
        focusLibrary()
        _opened = true
        _initFromHost()

        // A direct-launch entry (Moonlight's, kept): on either row.
        if (!showHiddenGames && !_directLaunchDone) {
            for (var s = 0; s < 2; ++s) {
                var sec = s === 0 ? "games" : "apps"
                var i = _modelOf(sec).getDirectLaunchAppIndex()
                if (i >= 0) {
                    _directLaunchDone = true
                    section = sec
                    appGrid.currentIndex = i
                    Qt.callLater(function() { appsRoot.launchFocused(false) })
                    break
                }
            }
        }
    }
    property bool _directLaunchDone: false

    // The rows fill when the host's list arrives — after the page opened, on a fresh host.
    Connections {
        target: appsRoot.gamesModel
        function onCountsChanged() {
            if (appsRoot.searching || appsRoot.carrying) return
            var m = appsRoot.appsModel
            if (m.remoteMonitorActive && appsRoot.section !== "apps") appsRoot.setSection("apps", false)
            if (appsRoot.appGrid && appsRoot.appGrid.count > 0 && appsRoot.appGrid.currentIndex < 0)
                appsRoot.appGrid.currentIndex = 0
        }
        function onComputerLost() { appsRoot.computerLost() }
    }
    Connections {
        target: appsRoot.appsModel
        function onCountsChanged() {
            if (appsRoot.searching || appsRoot.carrying) return
            if (appsRoot.appsModel.remoteMonitorActive && appsRoot.section !== "apps")
                appsRoot.setSection("apps", false)
        }
    }

    // ── The host went away ───────────────────────────────────────────────────
    // ⚠️ Never while a launch screen is up: going Home unloads this page, which owns the launch
    // screen's QML context (the 12/08 hang). Deferred to when the stack is back to one.
    property bool goHomeWhenIdle: false
    function computerLost() {
        if (stackView.depth > 1) {
            goHomeWhenIdle = true
            return
        }
        if (appShell) appShell.showHome()
    }

    Connections {
        target: stackView
        function onDepthChanged() {
            if (stackView.depth === 1 && appsRoot.goHomeWhenIdle) {
                appsRoot.goHomeWhenIdle = false
                if (appsRoot.appShell) appsRoot.appShell.showHome()
                return
            }
            // Back from a session, onto a page that never went away: the play time on screen
            // is stale and, under Last launched, so is the order. Then the cursor goes back on
            // what was just played, by name (the row may have moved).
            if (stackView.depth === 1) {
                appsRoot.gamesModel.refreshPlaytime()
                appsRoot.appsModel.refreshPlaytime()
                if (appsRoot._resumeCursorTo.length > 0) {
                    appsRoot._selectNamed(appsRoot._resumeCursorTo)
                    appsRoot._resumeCursorTo = ""
                }
                appsRoot.focusLibrary()
            }
        }
    }

    function _selectIn(view, appId) {
        if (!view || !view.appModel) return false
        var i = view.appModel.indexOfAppId(appId)
        if (i < 0) return false
        view.currentIndex = i
        view.positionViewAtIndex(i, view === wall ? GridView.Contain : ListView.Contain)
        return true
    }
    // An entry on whichever row or tab has it, the current one first.
    function _selectAnywhere(appId) {
        if (searching && _selectIn(appGrid, appId)) return true
        if (searching) exitSearch(false)
        var order = section === "apps" ? ["apps", "games"] : ["games", "apps"]
        for (var k = 0; k < 2; ++k) {
            var m = _modelOf(order[k])
            var i = m.indexOfAppId(appId)
            if (i >= 0) {
                section = order[k]
                appGrid.currentIndex = i
                appGrid.positionViewAtIndex(i, gridLayout ? GridView.Contain : ListView.Contain)
                return true
            }
        }
        return false
    }
    function _selectNamed(name) {
        var order = section === "apps" ? ["apps", "games"] : ["games", "apps"]
        for (var k = 0; k < 2; ++k) {
            var i = _modelOf(order[k]).indexOfAppNamed(name)
            if (i >= 0) {
                if (searching) exitSearch(false)
                section = order[k]
                appGrid.currentIndex = i
                appGrid.positionViewAtIndex(i, gridLayout ? GridView.Contain : ListView.Contain)
                return true
            }
        }
        return false
    }

    function setSection(s, byUser) {
        if (carrying) return
        if (!gridLayout && _modelOf(s).rowCount() === 0) return   // an empty row is not a stop
        section = s
        if (byUser) gamesModel.saveTab(s)
        if (appGrid.currentIndex < 0 && appGrid.count > 0) appGrid.currentIndex = 0
        focusLibrary()
    }

    // ── LB/RB: the ring Search · GAMES · APPS (§9.2) ─────────────────────────
    function switchRing(dir) {
        if (carrying) return
        var ring = ["search", "games", "apps"]
        var cur = searching ? "search" : section
        var next = ring[(ring.indexOf(cur) + (dir < 0 ? -1 : 1) + 3) % 3]
        // On the Shelf an empty row is skipped: the ring goes on to the next stop.
        if (!gridLayout && next !== "search" && _modelOf(next).rowCount() === 0)
            next = ring[(ring.indexOf(next) + (dir < 0 ? -1 : 1) + 3) % 3]
        if (next === "search") { enterSearch(false); return }
        if (searching) exitSearch(false)
        setSection(next, true)
    }

    // ── Start: the order of the row / tab with the focus ─────────────────────
    function cycleSort() {
        if (carrying || searching || !appGrid || !appGrid.appModel) return
        var m = appGrid.appModel
        var id = focusedAppId
        // One order for GAMES and APPS together (03/12/2026, Marcello).
        var mode = (m.sortMode + 1) % 3
        gamesModel.sortMode = mode
        appsModel.sortMode = mode
        if (id >= 0) _selectIn(appGrid, id)
        else if (appGrid.count > 0) { appGrid.currentIndex = 0; _toStart(appGrid) }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Moving an entry (RS / M)
    // ═════════════════════════════════════════════════════════════════════════
    // Shelf: picked up and carried; Grid: moved to the other tab at once (8.8.4).
    property bool carrying: false
    property var  _carrySnapshot: null
    property int  _carryId: -1
    property string _carryFrom: ""

    // RS / M moves an entry only where the order is the user's (03/12/2026, Marcello): in Custom. In
    // A-Z and Last launched the button does nothing and the bar does not offer it.
    readonly property bool _canMove: !searching && focusedMovable && !!appGrid && !!appGrid.appModel
                                     && appGrid.appModel.sortMode === 1

    function moveFocused() {
        if (!_canMove || appGrid.currentIndex < 0) return
        if (gridLayout) {
            var id = focusedAppId
            var m = appGrid.appModel
            var toApps = m.moveToOtherTab(appGrid.currentIndex)
            _modelOf(toApps ? "apps" : "games").reload()
            section = toApps ? "apps" : "games"
            gamesModel.saveTab(section)
            _selectIn(wall, id)
            focusLibrary()
            return
        }
        if (carrying) { drop(); return }
        _carrySnapshot = gamesModel.orderSnapshot()
        _carryId = focusedAppId
        _carryFrom = section
        carrying = true
    }
    function drop() {
        carrying = false
        _carrySnapshot = null
        searchModel.reload()
    }
    function cancelCarry() {
        if (!carrying) return
        var id = _carryId
        gamesModel.restoreOrder(_carrySnapshot)
        appsModel.reload()
        carrying = false
        _carrySnapshot = null
        section = _carryFrom
        if (!_selectIn(appGrid, id)) _selectAnywhere(id)
        focusLibrary()
    }
    // ←→ along the row: only in Custom, where the order is the user's.
    function carryAlong(d) {
        var v = appGrid
        if (!v.appModel || v.appModel.sortMode !== 1) return
        if (v.appModel.moveInOrder(v.currentIndex, d)) _selectIn(v, _carryId)
    }
    // ↑↓ to the other row, at the same place in it when that row is in Custom.
    function carryAcross(d) {
        var to = d > 0 ? "apps" : "games"
        if (to === section) return
        var v = appGrid
        var pos = v.currentIndex
        var toApps = v.appModel.moveToOtherTab(pos)
        var target = _modelOf(toApps ? "apps" : "games")
        target.reload()
        target.placeAt(_carryId, pos)
        section = toApps ? "apps" : "games"
        _selectIn(appGrid, _carryId)
        focusLibrary()
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Search (8.4.0)
    // ═════════════════════════════════════════════════════════════════════════
    // The first stop of the ring; '/' or Ctrl+F. It searches what ALL showed in 8.8.4: games and
    // apps, never the 2.0 host controls. One row of RESULTS on the Shelf, a grid on the Grid.
    readonly property bool searchKeyboardOpen: searchKeyboard.visible
    readonly property bool searchTyping: searching && searchField.activeFocus
    readonly property bool searchHasText: searchField.text.length > 0
    property string _sectionBeforeSearch: "games"

    // For the capture tool only (S23): the search without the on-screen keyboard, and its results —
    // never a key that could launch the game in focus.
    function devSearch(unused) { enterSearch(false); focusSearch() }
    // For the capture tool only (S26): the focused game's page, as View does — no key, nothing launched.
    function devOpenGame(unused) { openCustomizeForFocused() }
    // For the capture tool only (S25): the host's answer with made-up words, «done» or «confirm».
    // Marked _devOnly, so accepting it launches nothing.
    function devHostNoticePreview(kind) {
        hostNoticeDialog._devOnly = true
        if (kind === "confirm")
            showHostNotice("Another client is streaming. Launch Remote Monitor again within 60 seconds to take over.", true, 0, "Remote Monitor")
        else
            showHostNotice("Remote Input disconnected.", false, 0, "Remote Input")
    }
    // For the capture tool only (S24): the quit question with made-up names, «stop» or «swap». It is
    // marked _devOnly, so accepting it quits nothing.
    function devQuitPreview(kind) {
        quitAppDialog._devOnly = true
        quitAppDialog.model = null
        quitAppDialog.appName = "Forza Horizon 6"
        quitAppDialog.boxArt = ""
        quitAppDialog.segueToStream = kind === "swap"
        quitAppDialog.nextAppName = kind === "swap" ? "Phantom Blade Zero" : ""
        quitAppDialog.nextBoxArt = ""
        quitAppDialog.nextAppId = 0
        quitAppDialog.open()
    }
    function devSearchResults(unused) { showResults() }
    function devSearchKeyboard(unused) { enterSearch(false); focusSearch(); searchKeyboard.open() }

    function enterSearch(withKeyboard) {
        if (carrying) return
        if (!searching) {
            _sectionBeforeSearch = section
            searchModel.reload()
            searching = true
            var v = appGrid
            v.currentIndex = v.count > 0 ? 0 : -1
            _toStart(v)
        }
        if (withKeyboard) openKeyboard()
        else {
            closeKeyboard()
            searchField.forceActiveFocus()
        }
    }
    /// Leaves search; keepSelection puts the cursor on the entry found, where it lives.
    function exitSearch(keepSelection) {
        if (!searching) return
        var id = keepSelection && _cur ? _cur._appId : -1
        closeKeyboard()
        searchField.text = ""
        searchDebounce.stop()
        searchModel.setFilterText("")
        searching = false
        section = _sectionBeforeSearch
        if (id >= 0) _selectAnywhere(id)
        focusLibrary()
    }
    function _applyQuery() {
        if (!searching) return
        if (!searchModel.setFilterText(searchField.text)) return
        appGrid.currentIndex = appGrid.count > 0 ? 0 : -1
        _toStart(appGrid)
    }
    // ⚠️ positionViewAtBeginning() on a horizontal row puts its first entry at x = 0, outside the
    // 72-unit margin every other row keeps (review 26/11/2026: RESULTS started on the window's edge
    // and ran off the right). The row is also laid out a moment later, when the search model has
    // its count: so the margin is set again once the layout is done.
    function _toStart(v) {
        v.positionViewAtBeginning()
        if (v === resultsRow || v === gamesRow || v === appsRow)
            Qt.callLater(function() { v.contentX = -v.leftMargin })
    }
    function openKeyboard() {
        searchField.forceActiveFocus()
        searchKeyboard.open()
    }
    function closeKeyboard() { searchKeyboard.close() }
    function focusSearch() {
        closeKeyboard()
        searchField.forceActiveFocus()
    }
    function showResults() {
        searchDebounce.stop()
        _applyQuery()
        closeKeyboard()
        if (appGrid.count === 0) {
            searchField.forceActiveFocus()
            return
        }
        if (appGrid.currentIndex < 0) appGrid.currentIndex = 0
        focusLibrary()
    }
    function searchBackspace() {
        var p = searchField.cursorPosition
        if (p > 0) searchField.remove(p - 1, p)
    }
    /// B / Escape / the B prompt, through AppShell._goBack(): a move is put back first, then the
    /// keyboard closes, the typed text clears, the search closes. False = leave the page.
    function backOut() {
        if (carrying) {
            cancelCarry()
            return true
        }
        if (searchKeyboardOpen) {
            closeKeyboard()
            return true
        }
        if (searchTyping && searchField.text.length > 0) {
            searchField.clear()
            return true
        }
        if (searching) {
            exitSearch(true)
            return true
        }
        return false
    }
    Timer {
        id: searchDebounce
        interval: 150
        onTriggered: appsRoot._applyQuery()
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Launch, resume, stop
    // ═════════════════════════════════════════════════════════════════════════
    // What was launched, by name, so the cursor can go back on it (see onDepthChanged).
    property string _resumeCursorTo: ""

    function launchSegue(name, art, session, resume, appId) {
        if (!session) {
            console.warn("[launch] no session for " + name)
            return
        }
        appsRoot._resumeCursorTo = name
        var component = Qt.createComponent("StreamSegue.qml")
        if (component.status !== Component.Ready) {
            console.warn("StreamSegue.qml not ready:", component.errorString())
            return
        }
        var segue = component.createObject(stackView, {
            "appName":          name,
            "boxArt":           art,
            "session":          session,
            "isResume":         resume,
            "hostBadge":        appsRoot._hostLinkBadge(),
            "onLaunchNoticeFn": function(text, confirm) {
                appsRoot.showHostNotice(text, confirm, appId, name)
            },
            "onSessionEndedFn": function() {
                if (appsRoot.appShell)
                    appsRoot.appShell.noteStreamEnded(appsRoot.computerIndex, appsRoot.hostName)
            }
        })
        if (Window.window) Window.window.markStreamLaunching()
        stackView.push(segue)
    }

    // A new launch goes through the lock check (7.0.0, #35); the row is found again by id when
    // it runs, which can be seconds from now.
    function launchNew(model, name, art, appId) {
        var run = function () {
            var i = model ? model.indexOfAppId(appId) : -1
            if (i < 0) {
                console.warn("[launch] " + name + " is no longer on this host")
                return
            }
            appsRoot.launchSegue(name, art, model.createSessionForApp(i), false, appId)
        }
        if (appShell) appShell.launchWhenUnlocked(computerIndex, hostName, run, "apps")
        else          run()
    }
    Component.onDestruction: if (appShell) appShell.dropLaunchWhenUnlocked("apps")

    /// A on the focused entry: Resume, Open, Play — asking first to quit another game.
    function launchFocused(quitExistingApp) {
        if (carrying) { drop(); return }
        if (!_cur || !appGrid.appModel) return
        if (Window.window && (Window.window._streamJustEnded === true || Window.window._streamLaunching === true))
            return
        var m = appGrid.appModel
        var index = appGrid.currentIndex
        var appId = _cur._appId, name = _cur._appName, art = _cur._boxArt, control = _cur._control
        var runningId = m.getRunningAppId()
        // A host control runs beside the game: it never asks to quit first.
        if (runningId !== 0 && runningId !== appId && control === "") {
            if (quitExistingApp) {
                quitAppDialog.model = m
                quitAppDialog.appName = m.getRunningAppName()
                quitAppDialog.boxArt = m.getRunningAppBoxArt()
                quitAppDialog.segueToStream = true
                quitAppDialog.nextAppName = name
                quitAppDialog.nextBoxArt = art
                quitAppDialog.nextAppId = appId
                quitAppDialog.open()
            }
            return
        }
        if (runningId === 0 && control === "") {
            launchNew(m, name, art, appId)
            return
        }
        launchSegue(name, art, m.createSessionForApp(index), runningId === appId, appId)
    }

    function stopFocusedApp() {
        if (!focusedAppIsRunning || !appGrid.appModel) return
        var m = appGrid.appModel
        quitAppDialog.model = m
        quitAppDialog.appName = m.getRunningAppName()
        quitAppDialog.boxArt = m.getRunningAppBoxArt()
        quitAppDialog.segueToStream = false
        quitAppDialog.open()
    }

    // View / G: the game's page (9.0.0, plan phase 6) — a page of AppShell, no longer a popup.
    function openCustomizeForFocused() {
        if (!_cur || !appGrid.appModel || appGrid.currentIndex < 0 || !appShell) return
        appShell.openGamePage(appGrid.appModel, _cur._appId, _cur._appName, focusedBoxArt, hostProfileName, focusedStore)
    }
    // Back from it: a Reset stats can change the order (Last launched) — put right now, by id.
    function gamePageClosed() {
        var id = focusedAppId
        gamesModel.refreshPlaytime()
        appsModel.refreshPlaytime()
        if (id >= 0) _selectIn(appGrid, id)
        focusLibrary()
    }

    function toggleLibraryLayout() {
        if (carrying) return
        var id = focusedAppId
        Theme.libraryGrid = !gridLayout
        Qt.callLater(function() {
            if (id >= 0) appsRoot._selectIn(appsRoot.appGrid, id)
            appsRoot.focusLibrary()
        })
    }

    // ── Host notices (5.9.0) ─────────────────────────────────────────────────
    function showHostNotice(text, confirm, appId, name) {
        hostNoticeDialog.text = text
        hostNoticeDialog.confirm = confirm
        hostNoticeDialog.appId = appId
        hostNoticeDialog.appName = name
        hostNoticeDialog.open()
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Profile, link, store badges
    // ═════════════════════════════════════════════════════════════════════════
    function _formatNicSpeed(raw) {
        if (raw === "" || raw === null) return ""
        var mbps = parseInt(raw)
        if (isNaN(mbps)) return raw
        if (mbps >= 1000) {
            var gbps = mbps / 1000
            return (gbps === Math.floor(gbps) ? gbps.toFixed(0) : gbps.toFixed(1)) + " Gbps"
        }
        return mbps + " Mbps"
    }
    onHostComputerModelChanged: _initFromHost()
    onComputerIndexChanged:    _initFromHost()

    property int  _localMbps: 0
    property int  _hostMbps: 0
    property bool _hostAllowsLink: false
    // How this device reaches the host (NETINFO "via", StreamTweak 10.5.0), for the link badge.
    property string _hostVia: ""
    // The link badge of the header, for the launch curtain (10/12/2026): the same words and icon.
    function _hostLinkBadge() {
        if (hostNicSpeed.length === 0) return null
        return { text: _hostVia === "wifi" ? qsTr("Wi-Fi") : hostNicSpeed,
                 glyph: _hostVia === "wifi" ? ""
                      : _hostVia === "tailscale" || _hostVia === "other" ? "" : "" }
    }
    // The host declines SETSPEED while a session counts as running (and its grace after one).
    property bool _hostSessionActive: false
    readonly property bool _effMatchLink:
        (hostOverride && hostOverride.matchlink !== undefined)
            ? hostOverride.matchlink === true : StreamingPreferences.matchHostLinkSpeed
    readonly property bool _willSwitchLink:
        _effMatchLink && _hostAllowsLink && !_hostSessionActive && _localMbps > 0 && _hostMbps > _localMbps
    function _fmtMbps(m) { return m >= 1000 ? (m / 1000) + " Gbps" : m + " Mbps" }

    // hostOverride is assigned from an invokable: re-read on every profile change.
    function _refreshProfile() {
        if (!hostComputerModel || computerIndex < 0) return
        hostProfileSlot = hostComputerModel.hostActiveProfile(computerIndex)
        hostProfileName = hostProfileSlot >= 0 ? hostComputerModel.hostActiveProfileName(computerIndex) : ""
        hostOverride    = hostComputerModel.hostActiveOverride(computerIndex)
    }
    function cycleProfile(dir) {
        if (!hostComputerModel || computerIndex < 0 || hostProfileCount < 1) return
        hostComputerModel.cycleHostProfile(computerIndex, dir)
        _refreshProfile()
    }
    property string _hostPicture: ""
    function _initFromHost() {
        if (!hostComputerModel || computerIndex < 0) return
        hostComputerModel.requestStreamTweakStatus(computerIndex)
        var link = hostComputerModel.probeLocalLink(computerIndex)
        _localMbps = link.usable === true ? link.mbps : 0
        hostComputerModel.requestHostNetInfo(computerIndex)
        hostProfileCount = hostComputerModel.hostProfileCount(computerIndex)
        _refreshProfile()
        storeMap = hostComputerModel.getCachedAppStores(computerIndex)
        hostComputerModel.requestAppStores(computerIndex)
        _hostPicture = hostComputerModel.hostStageImage(computerIndex)
    }
    // The host's picture is per theme (§89.21).
    readonly property bool _light: Theme.light
    on_LightChanged: _initFromHost()
    Connections {
        target: hostComputerModel
        function onStreamTweakStatusReceived(idx, status) {
            if (idx === appsRoot.computerIndex) {
                appsRoot.hostNicSpeed = appsRoot._formatNicSpeed(status)
                var m = parseInt(status)
                appsRoot._hostMbps = isNaN(m) ? 0 : m
            }
        }
        function onHostNetInfoReceived(idx, info) {
            if (idx === appsRoot.computerIndex) {
                appsRoot._hostAllowsLink = info.allowsLinkControl === true
                if (info.via !== undefined) appsRoot._hostVia = info.via
                if (info.sessionActive !== undefined)
                    appsRoot._hostSessionActive = info.sessionActive === true
            }
        }
        function onAppStoresReceived(idx, stores) {
            if (idx === appsRoot.computerIndex) appsRoot.storeMap = stores
        }
    }

    // ── Wallpapers and logos (phase 4) ───────────────────────────────────────
    // Only what is on screen: the focused game and its two neighbours (plan §4.3).
    onFocusedAppNameChanged: Qt.callLater(_askArt)
    function _askArt() {
        if (!hostComputerModel || !appGrid) return
        var i = appGrid.currentIndex
        for (var d = -1; d <= 1; ++d) {
            var it = appGrid.itemAtIndex ? appGrid.itemAtIndex(i + d) : null
            if (it && !it._isApp && it._control === "" && it._appName !== "")
                hostComputerModel.requestGameArt(hostUuid, it._appName)
        }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Keys
    // ═════════════════════════════════════════════════════════════════════════
    // Page-level, not global Shortcuts: a dialog on top has the focus and sees its keys first.
    // Select is Key_F13, Start Key_F18, the sticks' clicks Key_F19 (RS) and Key_F20 (LS), the
    // shoulders Key_F16/F17, the triggers Key_F14/F15 (sdlgamepadkeynavigation.cpp).
    Keys.onHangupPressed: { if (appShell) appShell.openSettings() }
    Keys.onMenuPressed: function(event) {
        if (focusedAppIsRunning) stopFocusedApp()
        event.accepted = true
    }
    Keys.onPressed: function(event) {
        var k = event.key
        if (k === Qt.Key_F13 || k === Qt.Key_G) {
            if (!carrying) openCustomizeForFocused()
        } else if (k === Qt.Key_Y || k === Qt.Key_S) {
            if (appShell) appShell.openSettings()
        } else if (k === Qt.Key_X) {
            if (focusedAppIsRunning) stopFocusedApp()
        } else if (k === Qt.Key_F20 || k === Qt.Key_V) {
            if (!event.isAutoRepeat) toggleLibraryLayout()
        } else if (k === Qt.Key_F16 || k === Qt.Key_PageUp) {
            switchRing(-1)
        } else if (k === Qt.Key_F17 || k === Qt.Key_PageDown) {
            switchRing(1)
        } else if (k === Qt.Key_F18 || k === Qt.Key_P) {
            cycleSort()
        } else if (k === Qt.Key_F19 || k === Qt.Key_M) {
            if (!event.isAutoRepeat) moveFocused()
        } else if (k === Qt.Key_F14 || k === Qt.Key_Q) {
            if (!carrying) cycleProfile(-1)
        } else if (k === Qt.Key_F15 || k === Qt.Key_E) {
            if (!carrying) cycleProfile(1)
        } else if (k === Qt.Key_Slash || event.matches(StandardKey.Find)) {
            enterSearch(false)
        } else {
            return
        }
        event.accepted = true
    }

    // ═════════════════════════════════════════════════════════════════════════
    // The status bar's prompts (AppShell._hintsApps) — kinds come back as barAction()
    // ═════════════════════════════════════════════════════════════════════════
    readonly property var barHints: {
        if (searchKeyboardOpen) return []
        if (searchTyping) {
            var typing = InputHints.padActive
                ? [ { btn: "A",     key: "Enter", act: qsTr("Keyboard"), kind: "apps:oskOpen" },
                    { btn: "START", key: "",      act: qsTr("Results"),  kind: "apps:oskDone" },
                    { btn: "Y",     key: "",      act: qsTr("Settings"), kind: "settings" } ]
                : [ { btn: "A",     key: "Enter", act: qsTr("Results"),  kind: "apps:oskDone" } ]
            return typing.concat([ { btn: "B", key: "Esc",
                                     act: searchHasText ? qsTr("Clear") : qsTr("Close search"), kind: "back" } ])
        }
        if (carrying) {
            // Carrying happens only in Custom (03/12/2026), so ◀ ▶ always moves.
            var c = []
            c.push({ btn: "", key: "", act: "◀ ▶  " + qsTr("Move"), kind: "none" })
            c.push({ btn: "", key: "", act: "▲ ▼  " + (section === "games" ? qsTr("To APPS") : qsTr("To GAMES")), kind: "none" })
            c.push({ btn: "A", key: "Enter", act: qsTr("Put down"), kind: "apps:drop" })
            c.push({ btn: "B", key: "Esc", act: qsTr("Cancel"), kind: "back" })
            return c
        }
        var h = []
        // Play, Per-game settings and Stop live here, in both layouts (S22, 03/12/2026: the Shelf's
        // buttons under the title are gone).
        if (focusedAppName.length > 0) {
            h.push({ btn: "A", key: "Enter", act: focusedVerb, kind: "apps:launch" })
            h.push({ btn: "SELECT", key: "G", act: qsTr("Per-game settings"), kind: "apps:customize" })
            if (focusedAppIsRunning) h.push({ btn: "X", key: "X", act: qsTr("Stop"), kind: "apps:stop" })
        }
        h.push({ btn: "Y", key: "Y", act: qsTr("Settings"), kind: "settings" })
        h.push({ btn: "B", key: "Esc", act: searching ? qsTr("Close search") : qsTr("Back"), kind: "back" })
        if (!searching && appGrid && appGrid.appModel)
            h.push({ btn: "START", key: "P", act: qsTr("Order: %1").arg(_sortName(appGrid.appModel)), kind: "apps:sort" })
        if (_canMove)
            h.push({ btn: "RS", key: "M",
                     act: gridLayout ? (focusedIsApp ? qsTr("Move to GAMES") : qsTr("Move to APPS")) : qsTr("Move"),
                     kind: "apps:move" })
        h.push({ btn: "LS", key: "V", act: gridLayout ? qsTr("Shelf") : qsTr("Grid"), kind: "apps:layout" })
        return h
    }
    function barAction(kind) {
        switch (kind) {
        case "launch":    launchFocused(true); break
        case "customize": openCustomizeForFocused(); break
        case "stop":      stopFocusedApp(); break
        case "sort":      cycleSort(); break
        case "move":      moveFocused(); break
        case "drop":      drop(); break
        case "layout":    toggleLibraryLayout(); break
        case "oskOpen":   openKeyboard(); break
        case "oskDone":   showResults(); break
        }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Background
    // ═════════════════════════════════════════════════════════════════════════
    // ⚠️ Drawn by AppShell (appsBackdrop), not here: the page stops under the title strip and
    // above the status bar, and the wallpaper must run under both, as Home's picture does. The
    // page says what to show; AppShell's GameBackdrop is also the glass's backdrop.
    readonly property string backdropGame: _focusedIsGame ? focusedAppName : ""
    readonly property string backdropCover: _focusedIsGame ? focusedBoxArt : ""
    readonly property string backdropHostPicture: _hostPicture

    // ═════════════════════════════════════════════════════════════════════════
    // Header: the host, its profile and link; the ring in a pill
    // ═════════════════════════════════════════════════════════════════════════
    // Where the header ended when the host's block hung from the ring's top (until 10/12/2026): what
    // is under the header is still placed from here, so centring the block moves nothing below it.
    readonly property real _headerBottom: _m(36) + hostBlock.height
    Column {
        id: hostBlock
        x: appsRoot._m(64)
        // Centred on the ring's line, which is the clock's (Marcello, 10/12/2026: «allineato e
        // centrato» with them, as Home's wordmark is): hung from the ring's top, the two lines of
        // name and chips stood about 10 px below the ring and the clock.
        y: Math.round(ringPill.y + (ringPill.height - height) / 2)
        spacing: appsRoot._m(6)

        Row {
            spacing: appsRoot._m(14)
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: appsRoot._m(12); height: width; radius: width / 2
                color: Theme.online
            }
            StageText {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: appsRoot.hostName
                font.pixelSize: Theme.pxH1
                font.weight: Font.DemiBold
            }
            // The profile between its triggers, as on Home (8.8.4: beside the host's name).
            Row {
                visible: appsRoot._hasProfiles
                anchors.verticalCenter: parent.verticalCenter
                spacing: appsRoot._m(8)
                ProfileShoulder {
                onDark: true
                    anchors.verticalCenter: parent.verticalCenter
                    size: appsRoot._m(26)
                    buttonKey: "LT"; keyLabel: "Q"
                    onTriggered: appsRoot.cycleProfile(-1)
                }
                Chip {
                    _k: appsRoot._k
                    selected: true
                    anchors.verticalCenter: parent.verticalCenter
                    label: appsRoot.hostProfileSlot >= 0 && appsRoot.hostProfileName.length > 0
                           ? appsRoot.hostProfileName : qsTr("Global")
                }
                ProfileShoulder {
                onDark: true
                    anchors.verticalCenter: parent.verticalCenter
                    size: appsRoot._m(26)
                    buttonKey: "RT"; keyLabel: "E"
                    onTriggered: appsRoot.cycleProfile(1)
                }
            }
            Chip {
                _k: appsRoot._k
                visible: appsRoot.isTailscaleClone
                anchors.verticalCenter: parent.verticalCenter
                label: qsTr("Tailscale")
            }
            // The link: the same words as Home's dock, in the same order of precedence.
            Chip {
                readonly property bool _restoring: appsRoot.appShell && appsRoot.appShell._linkRestoreActive
                readonly property bool _matching: appsRoot.appShell && appsRoot.appShell._hostLinkChanging
                _k: appsRoot._k
                visible: _restoring || _matching || appsRoot._willSwitchLink
                anchors.verticalCenter: parent.verticalCenter
                amber: !(_restoring && appsRoot.appShell._linkRestoreDone)
                label: _restoring ? (appsRoot.appShell._linkRestoreDone ? qsTr("Link back") : qsTr("Restoring"))
                     : _matching ? qsTr("Matching")
                     : qsTr("On launch → %1").arg(appsRoot._fmtMbps(appsRoot._localMbps))
            }
        }
        // What the next launch will look like, and the host's link. (No address since 01/12/2026,
        // Marcello: the dock on Home shows none either, and «Hide host IP addresses» went with it.)
        // S21 (Marcello, 03/12/2026): the same badges as Home's dock, grouped by subject with their icons
        // (DockBadge) — they were one line of text broken by dots.
        Row {
            spacing: Math.round(6 * Theme.k)
            Repeater {
                model: {
                    var video = [appsRoot._resLabel(), appsRoot._effFps + " FPS"]
                    if (appsRoot._effHdr) video.push("HDR")
                    return [
                        { glyph: "\uE714", text: video.join(" · ") },                                   // Video
                        { glyph: "\uEC4A", text: (appsRoot._effBitrate / 1000).toFixed(0) + " Mbps" },  // SpeedHigh
                        { glyph: "\uE81E", text: appsRoot._codecLabel(appsRoot._effCodec) },             // MapLayers
                        { glyph: "\uE767", text: appsRoot._audioLabel(appsRoot._effAudio) }              // Volume
                    ]
                }
                DockBadge { text: modelData.text; glyph: modelData.glyph }
            }
            // A dot between this device's badges and the host's, as on Home (Marcello, 04/12/2026).
            Text {
                visible: appsRoot.hostNicSpeed.length > 0
                anchors.verticalCenter: parent.verticalCenter
                text: "·"
                color: Theme.stageText2
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                font.bold: true
            }
            // The host's network card, its icon saying how this device reaches it — as on Home.
            DockBadge {
                visible: appsRoot.hostNicSpeed.length > 0
                text: appsRoot._hostVia === "wifi" ? qsTr("Wi-Fi") : appsRoot.hostNicSpeed
                glyph: appsRoot._hostVia === "wifi" ? "\uE701"
                     : appsRoot._hostVia === "tailscale" || appsRoot._hostVia === "other" ? "\uE968" : "\uE839"
            }
        }
    }

    // The ring: [LB] search · GAMES · APPS [RB]; on the Grid with the counts, and the order on Start.
    // Where the ring rests (its centre), for the glide to and from Home.
    readonly property real ringRestCx: (ringPill._leftEdge + ringPill._rightEdge) / 2
    Item {
        id: ringPill
        y: appsRoot._m(36)
        // Centred in the room between the host's block and the clock (03/12/2026, Marcello).
        readonly property real _leftEdge: hostBlock.x + hostBlock.width
        readonly property real _rightEdge: appsRoot.appShell ? appsRoot.appShell.statusClusterLeft : parent.width
        x: Math.round((appsRoot.appShell ? appsRoot.appShell.stripCx(1, appsRoot.ringRestCx)
                                         : appsRoot.ringRestCx) - width / 2)
        width: ringRow.implicitWidth + appsRoot._m(48)   // as Home's pill: the glyphs clear the rounded ends (25/11/2026)
        height: appsRoot._m(64)
        GlassPanel {
            anchors.fill: parent
            // A rounded rectangle, not a pill (26/11/2026, Marcello): the shape of every other control;
            // its stops' radius plus the 9 around them. No shadow, as the strips of Home and Settings.
            radius: appsRoot._m(17)
            onPicture: true
            shadow: false
        }
        Row {
            id: ringRow
            anchors.centerIn: parent
            spacing: appsRoot._m(6)
            ProfileShoulder {
                onDark: true
                anchors.verticalCenter: parent.verticalCenter
                size: appsRoot._m(26)
                buttonKey: "LB"; keyLabel: "PgUp"
                onTriggered: appsRoot.switchRing(-1)
            }
            // A little more room between the triggers and the stops (26/11/2026, Marcello).
            Item { width: appsRoot._m(10); height: 1 }
            RingStop {
                _k: appsRoot._k
                anchors.verticalCenter: parent.verticalCenter
                on: appsRoot.searching
                icon: "qrc:/res/search.svg"
                onClicked: appsRoot.enterSearch(false)
            }
            RingStop {
                _k: appsRoot._k
                anchors.verticalCenter: parent.verticalCenter
                on: !appsRoot.searching && appsRoot.section === "games"
                label: appsRoot.gridLayout ? qsTr("GAMES") + "  " + appsRoot.gamesModel.gamesCount : qsTr("GAMES")
                onClicked: { if (appsRoot.searching) appsRoot.exitSearch(false); appsRoot.setSection("games", true) }
            }
            RingStop {
                _k: appsRoot._k
                anchors.verticalCenter: parent.verticalCenter
                on: !appsRoot.searching && appsRoot.section === "apps"
                label: appsRoot.gridLayout ? qsTr("APPS") + "  " + appsRoot.appsModel.appsCount : qsTr("APPS")
                onClicked: { if (appsRoot.searching) appsRoot.exitSearch(false); appsRoot.setSection("apps", true) }
            }
            Item { width: appsRoot._m(10); height: 1 }
            ProfileShoulder {
                onDark: true
                anchors.verticalCenter: parent.verticalCenter
                size: appsRoot._m(26)
                buttonKey: "RB"; keyLabel: "PgDn"
                onTriggered: appsRoot.switchRing(1)
            }
            Rectangle {
                visible: appsRoot.gridLayout && !appsRoot.searching
                anchors.verticalCenter: parent.verticalCenter
                width: 1; height: appsRoot._m(26)
                color: Qt.rgba(1, 1, 1, 0.19)
            }
            ActionHint {
                visible: appsRoot.gridLayout && !appsRoot.searching
                anchors.verticalCenter: parent.verticalCenter
                buttonKey: "START"; keyLabel: "P"; size: appsRoot._m(26); onDark: true
            }
            StageText {
                visible: appsRoot.gridLayout && !appsRoot.searching
                anchors.verticalCenter: parent.verticalCenter
                shadow: false
                rightPadding: appsRoot._m(8)
                text: appsRoot._sortName(appsRoot._modelOf(appsRoot.section))
                font.pixelSize: Theme.pxBody
                font.weight: Font.Medium
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appsRoot.cycleSort() }
            }
        }
    }

    // ── Search field (8.4.0), under the pill while searching ─────────────────
    Item {
        id: searchBar
        visible: appsRoot.searching
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: ringPill.bottom
        anchors.topMargin: appsRoot._m(16)
        width: appsRoot._m(680)
        height: appsRoot._m(56)

        GlassPanel {
            anchors.fill: parent
            radius: appsRoot._m(14)   // a rounded rectangle, as the ring above it (26/11/2026)
            onPicture: true
            shadow: false
            hot: searchField.activeFocus
        }
        TextField {
            id: searchField
            anchors.fill: parent
            leftPadding: appsRoot._m(54)
            rightPadding: searchTools.width + appsRoot._m(16)
            maximumLength: 40
            color: Theme.stageText
            selectionColor: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
            selectedTextColor: Theme.stageText
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
            selectByMouse: true
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            background: Item {}
            Accessible.name: qsTr("Search")
            onTextChanged: if (appsRoot.searching) searchDebounce.restart()
            Keys.onPressed: function(event) {
                switch (event.key) {
                case Qt.Key_Menu:
                    appsRoot.searchBackspace()
                    event.accepted = true
                    break
                case Qt.Key_Return:
                case Qt.Key_Enter:
                    if (searchKeyboard.offer(event)) break
                    // fall through
                case Qt.Key_Down:
                    appsRoot.showResults()
                    event.accepted = true
                    break
                case Qt.Key_Escape:
                    if (searchField.text.length > 0) searchField.clear()
                    else appsRoot.exitSearch(true)
                    event.accepted = true
                    break
                case Qt.Key_F18:
                    appsRoot.showResults()
                    event.accepted = true
                    break
                case Qt.Key_F13:
                case Qt.Key_F19:
                    event.accepted = true
                    break
                }
            }
        }
        StageText {
            anchors.left: parent.left
            anchors.leftMargin: searchField.leftPadding
            anchors.verticalCenter: parent.verticalCenter
            visible: searchField.text.length === 0 && searchField.preeditText.length === 0
            secondary: true
            shadow: false
            text: qsTr("Search this library")
            font.pixelSize: Theme.pxBody
        }
        Image {
            anchors.left: parent.left
            anchors.leftMargin: appsRoot._m(20)
            anchors.verticalCenter: parent.verticalCenter
            width: appsRoot._m(22); height: width
            source: "qrc:/res/search.svg"
            sourceSize.width: width * Screen.devicePixelRatio
            sourceSize.height: height * Screen.devicePixelRatio
            opacity: 0.7
        }
        Row {
            id: searchTools
            anchors.right: parent.right
            anchors.rightMargin: appsRoot._m(14)
            anchors.verticalCenter: parent.verticalCenter
            spacing: appsRoot._m(4)
            StageText {
                anchors.verticalCenter: parent.verticalCenter
                // S23 (Marcello, 03/12/2026): the count once — over the row on the Shelf («RESULTS · 1»);
                // here only on the Grid, which has no row caption.
                visible: searchField.text.trim().length > 0 && appsRoot.gridLayout
                shadow: false
                secondary: true
                readonly property int _n: wall.count
                // Plural by hand: no translation is ever loaded.
                text: _n === 1 ? qsTr("1 result") : qsTr("%1 results").arg(_n)
                font.pixelSize: Theme.pxSmall
                rightPadding: appsRoot._m(6)
            }
            Repeater {
                model: [
                    { glyph: "×", tip: qsTr("Clear"), shown: searchField.text.length > 0 },
                    { glyph: "⌨", tip: qsTr("On-screen keyboard"), shown: !appsRoot.searchKeyboardOpen }
                ]
                delegate: Rectangle {
                    visible: modelData.shown
                    width: appsRoot._m(34); height: width
                    radius: width / 2
                    color: toolMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.14) : "transparent"
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.tip
                    Text {
                        anchors.centerIn: parent
                        text: modelData.glyph
                        color: Theme.stageText
                        // ⌨ is not in DM Sans; JetBrains Mono has both glyphs (measured).
                        font.family: Theme.monoFamily
                        font.pixelSize: Theme.pxBody
                    }
                    MouseArea {
                        id: toolMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (index === 0) {
                                searchField.clear()
                                searchField.forceActiveFocus()
                            } else appsRoot.openKeyboard()
                        }
                    }
                }
            }
        }
    }
    VirtualKeyboard {
        id: searchKeyboard
        target: searchField
        mode: "text"
        // Its prompts in the status bar, as every other keyboard since S9 (03/12/2026, Marcello: the
        // search's still drew its own row under the keys).
        appShell: appsRoot.appShell
        onAccepted: {
            close()
            appsRoot.showResults()
        }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // SHELF — the focused game, then GAMES and APPS (or RESULTS)
    // ═════════════════════════════════════════════════════════════════════════
    Column {
        id: gameInfo
        visible: !appsRoot.gridLayout && appsRoot.focusedAppName.length > 0
        x: appsRoot._m(100)
        // The room between the header (with air: 28/11/2026, at 120 a tall logo touched the host's
        // summary line) and the GAMES caption; the rows below are sized from what is left (_shelfRowH).
        readonly property real _top: appsRoot._headerBottom + appsRoot._m(36) + (appsRoot.searching ? appsRoot._m(40) : 0)
        readonly property real _bottom: appsRoot._gamesCapY - appsRoot._m(28)
        // Centred in that room (Marcello, 08/12/2026: it stood high, under the header), still on the
        // left. ⚠️ The logo's height is measured from _top, never from y: y depends on the height.
        y: _top + Math.max(0, (_bottom - _top - height) / 2)
        width: appsRoot._m(900)
        spacing: appsRoot._m(16)
        // Everything under the logo, for the logo's room above.
        readonly property real _restH: infoMeta.height + appsRoot._m(14) + (infoChips.visible ? infoChips.height + spacing : 0)
                                       + spacing

        // The logo, or the name where there is none (Desktop, the host controls, a game the
        // stores do not know).
        Item {
            width: parent.width
            // 150 units, less when the window is short: the block comes down from the top and the
            // rows go up from the bottom, and with the type of the theme (26/11/2026) at 1280 x 720
            // the buttons ran into the GAMES caption. What else the block holds is measured.
            height: Math.max(appsRoot._m(56), Math.min(appsRoot._m(150),
                        gameInfo._bottom - gameInfo._top - gameInfo._restH))
            readonly property string _logo: appsRoot._focusedIsGame && GameArt.revision >= 0
                                            ? GameArt.logo(appsRoot.focusedAppName) : ""
            Image {
                id: infoLogo
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                width: Math.min(parent.width, appsRoot._m(640))
                height: parent.height
                visible: parent._logo !== "" && status === Image.Ready
                source: parent._logo
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                horizontalAlignment: Image.AlignLeft
                verticalAlignment: Image.AlignBottom
                sourceSize.width: Math.round(width * Screen.devicePixelRatio)
                mipmap: true
                layer.enabled: visible
                layer.effect: MultiEffect {
                    shadowEnabled: true; shadowColor: "#000000"; shadowOpacity: 0.45
                    shadowBlur: 0.6; shadowVerticalOffset: Math.max(1, appsRoot._m(3))
                }
            }
            // The name only where there is no logo, or it cannot be read — never while the logo is
            // loading (Marcello, 08/12/2026: scrolling the covers, the name flashed before each logo).
            StageText {
                visible: parent._logo === "" || infoLogo.status === Image.Error
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                width: parent.width
                // As tall as the box, the type shrinking to fit it (a long name, a short window).
                // ⚠️ No maximumLineCount: with a line cap the text is already cut when Fit looks
                // at it, and Fit does nothing (§68).
                height: parent.height
                verticalAlignment: Text.AlignBottom
                textFormat: Text.PlainText
                text: appsRoot.focusedAppName
                wrapMode: Text.WordWrap
                fontSizeMode: Text.Fit
                minimumPixelSize: Theme.pxTitle
                font.pixelSize: Theme.pxGameTitle
                font.weight: Font.DemiBold
                lineHeight: 0.95
            }
        }

        // The store the host says the game comes from (StreamTweak's APPSTORES), as its logo, then a dot
        // and the line (03/12/2026, Marcello: the logo before the play time, a dot between, as between
        // the line's own parts) — white on the page's dark picture (_storeIcon's second argument).
        Row {
            width: parent.width
            spacing: appsRoot._m(10)
            // A little more air under the name or logo (03/12/2026, Marcello).
            topPadding: appsRoot._m(14)
        Image {
            id: storeLogo
            anchors.verticalCenter: parent.verticalCenter
            visible: source.toString().length > 0 && status === Image.Ready
            source: appsRoot._storeIcon(appsRoot.focusedStore, true)
            height: Math.round(infoMeta.font.pixelSize * 1.15)
            width: height
            sourceSize.width: Math.round(width * 2 * Screen.devicePixelRatio)
            sourceSize.height: Math.round(height * 2 * Screen.devicePixelRatio)
            fillMode: Image.PreserveAspectFit
        }
        StageText {
            id: storeDot
            visible: storeLogo.visible && infoMeta.text.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: "·"
            font.pixelSize: Theme.pxBody
        }
        StageText {
            id: infoMeta
            width: Math.min(implicitWidth, parent.width - (storeLogo.visible ? storeLogo.width + storeDot.width + 2 * parent.spacing : 0))
            anchors.verticalCenter: parent.verticalCenter
            // Light, as the focused row caption (03/12/2026, Marcello).
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: Theme.pxBody
            text: {
                var p = []
                // S21 (03/12/2026): the words of Home's tile — «Last played 20 h ago · 5 h 30 m total».
                if (appsRoot.focusedAppIsRunning) p.push(qsTr("streaming now"))
                if (appsRoot.focusedControl !== "") p.push(qsTr("a control of the host"))
                if (appsRoot.focusedAgo.length > 0) p.push(qsTr("last played %1").arg(appsRoot.focusedAgo))
                if (appsRoot.focusedPlaytime.length > 0) p.push(qsTr("%1 total").arg(appsRoot.focusedPlaytime))
                if (p.length === 0 && !appsRoot.focusedIsApp) p.push(qsTr("never launched from this device"))
                var t = p.join(" · ")
                return t.length ? t.charAt(0).toUpperCase() + t.slice(1) : t
            }
        }
        }

        Row {
            id: infoChips
            spacing: appsRoot._m(8)
            // The store moved beside the play time (03/12/2026).
            visible: ownChip.visible
            Chip {
                id: ownChip
                _k: appsRoot._k
                visible: appsRoot.focusedOverridden
                accent: true
                label: qsTr("Own settings")
            }
        }

        // No buttons under the title (S22, Marcello 03/12/2026, variant C of docs/mockups/serie/azioni-gioco):
        // the D-pad never reached them, they only showed what A and View do — that is the status bar's.
    }

    // The store's logo; `onDark` = drawn over light words on a dark picture (white logo), else the
    // _dark twin for dark words. Defaults to the theme.
    function _storeIcon(s, onDark) {
        var d = (onDark === undefined ? !Theme.light : onDark) ? "" : "_dark"
        var n = s === "Steam" ? "steam" : s === "Epic Games" ? "epic" : s === "GOG" ? "gog"
              : s === "Ubisoft Connect" ? "ubisoft" : s === "Xbox" ? "xbox"
              : s === "Battle.net" ? "battlenet" : s === "EA App" ? "ea" : ""
        return n ? "qrc:/res/store_" + n + d + ".svg" : ""
    }

    // The Shelf's covers (26/11/2026, Marcello: «sono piccole»): 170 wide, was 140, in a row of 300
    // (was 250) — the cover sits 22 below the row's top, so a focused one grows from its foot.
    // ⚠️ From the room left (28/11/2026, Marcello: «tanto spazio vuoto, con le cover piccole»): the
    // GAMES row takes what the game block (about 330 units under the header) and the APPS row leave,
    // between 300 and 460 units; the cover keeps its 170 : 300 to the row.
    readonly property int _shelfRowH: Math.max(_m(300), Math.min(_m(460),
        height - _m(64) - _m(124) - _m(22) - _m(30) - _m(40) - (_headerBottom + _m(36) + _m(330) + _m(36))))
    readonly property int _shelfCoverW: Math.round(_shelfRowH * 170 / 300)
    // The rows, from the bottom up (the status bar keeps its 64 units).
    readonly property int _appsRowY: height - _m(64) - _m(124)
    // 34 above the tiles (S21, 03/12/2026, Marcello): at 22 the focused tile — lifted, grown 5 % and
    // ringed — came up against «APPS · 4 · A-Z».
    readonly property int _appsCapY: _appsRowY - _m(34)
    readonly property int _gamesRowY: _appsCapY - _m(30) - _shelfRowH
    // A little higher than the mockup's: a picked-up cover rises 18 units and grows from its foot.
    readonly property int _gamesCapY: _gamesRowY - _m(40)

    // S21 (Marcello, 03/12/2026, variant A of docs/mockups/serie/scaffale): on GAMES only the games, their
    // row where the APPS row was; going down (D-pad, right stick, wheel, APPS on the ring) slides the
    // page up and the APPS come in from the foot. The positions above are the APPS layout; on GAMES
    // the rows stand _drop lower and the APPS are out of sight. The game block keeps its size.
    readonly property real _scroll: _scrollAnim
    property real _scrollAnim: section === "apps" && !gridLayout && !searching ? 1 : 0
    Behavior on _scrollAnim { enabled: !Theme.reduceAnimations; NumberAnimation { duration: Theme.motionBase; easing.type: Easing.OutCubic } }
    readonly property int _foldDrop: _m(124 + 34 + 30)
    readonly property real _drop: (1 - _scroll) * _foldDrop

    function _shelfToApps() {
        if (appsRow.count <= 0) return false
        section = "apps"
        if (appsRow.currentIndex < 0) appsRow.currentIndex = 0
        appsRow.forceActiveFocus()
        return true
    }
    function _shelfToGames() {
        if (gamesRow.count <= 0) return false
        section = "games"
        if (gamesRow.currentIndex < 0) gamesRow.currentIndex = 0
        gamesRow.forceActiveFocus()
        return true
    }
    // The right stick, pushed down or up past a third of its travel: one step between the rows.
    Connections {
        target: SdlGamepadKeyNavigation
        function onScrollVelocityChanged() {
            if (appsRoot.gridLayout || appsRoot.searching || appsRoot.carrying) return
            if (!gamesRow.activeFocus && !appsRow.activeFocus) return
            var v = SdlGamepadKeyNavigation.scrollVelocity
            if (v > 600 && appsRoot.section === "games") appsRoot._shelfToApps()
            else if (v < -600 && appsRoot.section === "apps") appsRoot._shelfToGames()
        }
    }
    // The mouse wheel does the same over the Shelf.
    WheelHandler {
        enabled: !appsRoot.gridLayout && !appsRoot.searching && !appsRoot.carrying
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: function(event) {
            if (event.angleDelta.y < 0 && appsRoot.section === "games") appsRoot._shelfToApps()
            else if (event.angleDelta.y > 0 && appsRoot.section === "apps") appsRoot._shelfToGames()
        }
    }

    // A row's caption: GAMES · 12 · Last launched, the order's prompt beside the focused one. Only the
    // name in capitals, no letter-spacing (G5 D6; S21, 03/12/2026).
    component Caption: Row {
        id: cap
        property string text: ""
        property bool focused: false
        property bool showSort: false
        property real k: 1
        spacing: Math.round(10 * k)
        StageText {
            anchors.verticalCenter: parent.verticalCenter
            text: cap.text
            font.pixelSize: Theme.pxSmall
            font.weight: Font.DemiBold
            color: cap.focused ? Theme.stageText : Theme.stageText2
        }
        ActionHint {
            visible: cap.showSort
            anchors.verticalCenter: parent.verticalCenter
            buttonKey: "START"; keyLabel: "P"
            size: Math.round(22 * cap.k)
            onDark: true
        }
    }

    Caption {
        visible: !appsRoot.gridLayout && !appsRoot.searching
        x: appsRoot._m(72)
        k: appsRoot._k
        focused: appsRoot.section === "games"
        showSort: focused && !appsRoot.carrying
        y: appsRoot._gamesCapY + appsRoot._drop
        text: qsTr("GAMES") + " · " + gamesRow.count + " · " + appsRoot._sortName(appsRoot.gamesModel)
    }
    Caption {
        visible: !appsRoot.gridLayout && !appsRoot.searching
        x: appsRoot._m(72)
        k: appsRoot._k
        focused: appsRoot.section === "apps"
        showSort: focused && !appsRoot.carrying
        y: appsRoot._appsCapY + appsRoot._drop
        opacity: appsRoot._scroll
        text: qsTr("APPS") + " · " + appsRow.count + " · " + appsRoot._sortName(appsRoot.appsModel)
    }
    Caption {
        visible: !appsRoot.gridLayout && appsRoot.searching
        x: appsRoot._m(72); y: appsRoot._gamesCapY
        k: appsRoot._k
        focused: true
        text: qsTr("RESULTS") + "  ·  " + resultsRow.count
    }

    // A horizontal row of the Shelf: the rows scroll with the focus, and the wheel works (a
    // Flickable that only moves sideways ignores it in Qt 6.12, §100.16).
    component ShelfRow: ListView {
        id: sr
        property AppModel appModel: null
        property real k: 1
        orientation: ListView.Horizontal
        model: appModel
        clip: false
        interactive: false
        // ⚠️ Bound to `interactive` by default: without this ←/→ would not move the focus.
        keyNavigationEnabled: true
        spacing: Math.round(22 * k)
        leftMargin: Math.round(72 * k)
        rightMargin: Math.round(72 * k)
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: Math.round(72 * k)
        preferredHighlightEnd: width - Math.round(72 * k)
        highlightMoveDuration: Theme.reduceAnimations ? 0 : Theme.motionBase
        highlightFollowsCurrentItem: true
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationWraps: false
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                var d = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                var max = Math.max(0, sr.contentWidth + sr.leftMargin + sr.rightMargin - sr.width)
                sr.contentX = Math.max(-sr.leftMargin, Math.min(max - sr.leftMargin, sr.contentX - d))
            }
        }
    }

    ShelfRow {
        id: gamesRow
        visible: !appsRoot.gridLayout && !appsRoot.searching
        enabled: visible
        k: appsRoot._k
        appModel: appsRoot.gamesModel
        x: 0; y: appsRoot._gamesRowY + appsRoot._drop
        width: appsRoot.width
        height: appsRoot._shelfRowH
        delegate: coverTile
        focus: !appsRoot.gridLayout && !appsRoot.searching && appsRoot.section === "games"
        Keys.onPressed: function(event) { appsRoot._shelfKey(event, gamesRow) }
    }
    ShelfRow {
        id: appsRow
        visible: !appsRoot.gridLayout && !appsRoot.searching
        enabled: visible
        k: appsRoot._k
        appModel: appsRoot.appsModel
        x: 0; y: appsRoot._appsRowY + appsRoot._drop
        opacity: appsRoot._scroll
        width: appsRoot.width
        height: appsRoot._m(124)
        delegate: appTile
        focus: !appsRoot.gridLayout && !appsRoot.searching && appsRoot.section === "apps"
        Keys.onPressed: function(event) { appsRoot._shelfKey(event, appsRow) }
    }
    ShelfRow {
        id: resultsRow
        visible: !appsRoot.gridLayout && appsRoot.searching
        enabled: visible
        k: appsRoot._k
        appModel: appsRoot.searchModel
        x: 0; y: appsRoot._gamesRowY
        width: appsRoot.width
        height: appsRoot._shelfRowH
        delegate: coverTile
        Keys.onPressed: function(event) { appsRoot._shelfKey(event, resultsRow) }
    }

    // The Shelf's own keys: A, ↑↓ between the rows (or to the search), and a move in progress.
    function _shelfKey(event, row) {
        var k = event.key
        if (k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Space) {
            launchFocused(true)
            event.accepted = true
            return
        }
        if (carrying) {
            if (k === Qt.Key_Left)  { carryAlong(-1);  event.accepted = true }
            else if (k === Qt.Key_Right) { carryAlong(1);  event.accepted = true }
            else if (k === Qt.Key_Up)    { carryAcross(-1); event.accepted = true }
            else if (k === Qt.Key_Down)  { carryAcross(1);  event.accepted = true }
            return
        }
        if (k === Qt.Key_Down && row === gamesRow && appsRow.count > 0) {
            _shelfToApps()
            event.accepted = true
        } else if (k === Qt.Key_Up && row === appsRow && gamesRow.count > 0) {
            _shelfToGames()
            event.accepted = true
        } else if (k === Qt.Key_Up && row === resultsRow) {
            focusSearch()
            event.accepted = true
        } else if (k === Qt.Key_Up || k === Qt.Key_Down) {
            event.accepted = true    // nowhere to go: kept here, not handed up to the shell
        }
    }

    // Empty rows: only the caption stays, with a line saying why (§9.5).
    StageText {
        visible: !appsRoot.gridLayout && !appsRoot.searching && gamesRow.count === 0
        x: appsRoot._m(72); y: appsRoot._gamesRowY + appsRoot._m(30)
        secondary: true
        text: qsTr("No games to show — some may be hidden on the host")
        font.pixelSize: Theme.pxBody
    }
    StageText {
        visible: !appsRoot.gridLayout && !appsRoot.searching && appsRow.count === 0
        x: appsRoot._m(72); y: appsRoot._appsRowY + appsRoot._m(20)
        secondary: true
        text: qsTr("No apps to show — some may be hidden on the host")
        font.pixelSize: Theme.pxBody
    }
    StageText {
        visible: appsRoot.searching && appsRoot.appGrid && appsRoot.appGrid.count === 0
                 && appsRoot.searchModel.filterText.trim().length > 0
        x: appsRoot.gridLayout ? (appsRoot.width - width) / 2 : appsRoot._m(72)
        y: appsRoot.gridLayout ? appsRoot.height * 0.45 : appsRoot._gamesRowY + appsRoot._m(30)
        secondary: true
        textFormat: Text.PlainText
        text: qsTr("No matches for “%1”").arg(appsRoot.searchModel.filterText.trim())
        font.pixelSize: Theme.pxBody
    }

    // ═════════════════════════════════════════════════════════════════════════
    // GRID — the wall of covers
    // ═════════════════════════════════════════════════════════════════════════
    PadScroll { flick: appsRoot.gridLayout ? wall : null }
    GridView {
        id: wall
        visible: appsRoot.gridLayout
        enabled: visible
        focus: appsRoot.gridLayout
        property AppModel appModel: appsRoot.searching ? appsRoot.searchModel
                                  : appsRoot.section === "apps" ? appsRoot.appsModel : appsRoot.gamesModel
        model: appModel
        delegate: coverTile
        // ⚠️ The view clips, so it reaches _pad past the covers on every side (23/11/2026, the
        // shadows «tranciate» of Settings): the focused cover grows from its foot and its ring,
        // the covers' shadows and the first row must not be cut by the edge.
        readonly property int _pad: appsRoot._m(40)
        x: appsRoot._m(64) - _pad
        // Under the whole header (28/11/2026): under the ring only, the focused cover rose over the
        // host's summary line on the left.
        y: Math.max(appsRoot.searching ? searchBar.y + searchBar.height : ringPill.y + ringPill.height,
                    appsRoot._headerBottom) + appsRoot._m(30) - _pad
        width: appsRoot.width - 2 * x
        height: appsRoot.height - y - appsRoot._m(70) + _pad
        leftMargin: _pad
        rightMargin: _pad
        topMargin: _pad
        bottomMargin: _pad
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationWraps: false
        // Settings → Interface → Grid cover size = how many FULL rows the wall shows, names
        // included (26/11/2026, Marcello): Large 2, Medium 3, Small 4. The tallest cell that fits
        // that many rows gives the widest cover; the columns are as many as the width needs at
        // that size (never fewer than 3), so 16:9 shows 7/11/14, 21:9 9/14/19, 32:9 14/21/28.
        readonly property int _rows: Theme.libraryCoverSize === 2 ? 2 : Theme.libraryCoverSize === 0 ? 4 : 3
        readonly property real _innerW: width - 2 * _pad
        readonly property real _innerH: height - 2 * _pad
        readonly property real _cellMaxW: (_innerH / _rows - appsRoot._m(70)) / 1.5 + appsRoot._m(30)
        readonly property int columns: Math.max(3, Math.ceil(_innerW / Math.max(1, _cellMaxW)))
        cellWidth: Math.floor(_innerW / columns)
        cellHeight: Math.floor((cellWidth - appsRoot._m(30)) * 1.5) + appsRoot._m(70)
        highlightRangeMode: SdlGamepadKeyNavigation.inputMode === "key" ? GridView.ApplyRange : GridView.NoHighlightRange
        preferredHighlightBegin: _pad
        preferredHighlightEnd: height - _pad
        highlightMoveDuration: Theme.reduceAnimations ? 0 : Theme.motionBase
        onCountChanged: if (count > 0 && currentIndex < 0) currentIndex = 0
        Keys.onPressed: function(event) {
            var k = event.key
            if (k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Space) {
                appsRoot.launchFocused(true)
                event.accepted = true
            } else if (k === Qt.Key_Up && appsRoot.searching && currentIndex < columns) {
                appsRoot.focusSearch()
                event.accepted = true
            }
        }
        ScrollBar.vertical: ThemedScrollBar { }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // The tiles
    // ═════════════════════════════════════════════════════════════════════════
    // A cover free on the wallpaper (Shelf and Grid): the picture, its shadow, the marks.
    Component {
        id: coverTile
        Item {
            id: ct
            readonly property var _view: ListView.view ? ListView.view : GridView.view
            readonly property bool _inWall: _view === wall
            // Exposed to the page (the entry in focus).
            readonly property int    _appId:      model.appid
            readonly property string _appName:    model.name || ""
            readonly property bool   _running:    model.running
            readonly property string _boxArt:     String(model.boxart || "")
            readonly property bool   _overridden: model.overridden
            readonly property bool   _isApp:      model.isApp
            readonly property bool   _movable:    model.movable
            readonly property string _control:    model.control || ""
            readonly property string _playtime:   model.playtime || ""
            readonly property string _ago:        model.ago || ""

            readonly property bool _current: _view && _view.currentIndex === index
            readonly property bool _hot: _current && _view.activeFocus
            readonly property bool _lifted: _hot && appsRoot.carrying

            width: _inWall ? wall.cellWidth : appsRoot._shelfCoverW
            height: _inWall ? wall.cellHeight : appsRoot._shelfRowH
            opacity: model.hidden ? 0.45 : 1.0

            Item {
                id: art
                width: ct._inWall ? ct.width - appsRoot._m(30) : appsRoot._shelfCoverW
                height: Math.round(width * 1.5)
                x: (ct.width - width) / 2
                y: (ct._inWall ? appsRoot._m(10) : appsRoot._m(22)) + (ct._lifted ? -appsRoot._m(18) : 0)
                Behavior on y { enabled: !Theme.reduceAnimations; NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic } }
                scale: ct._lifted ? 1.12 : ct._hot ? 1.07 : 1.0
                transformOrigin: Item.Bottom
                Behavior on scale { enabled: !Theme.reduceAnimations; NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic } }

                RectangularShadow {
                    anchors.fill: parent
                    radius: appsRoot._m(12)
                    offset.y: ct._lifted ? appsRoot._m(26) : appsRoot._m(12)
                    blur: ct._lifted ? appsRoot._m(48) : appsRoot._m(30)
                    spread: -appsRoot._m(4)
                    color: ct._lifted ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.45) : "#a0000000"
                }
                Rectangle {
                    anchors.fill: parent
                    radius: appsRoot._m(12)
                    visible: pic.status !== Image.Ready
                    color: Qt.rgba(0.12, 0.17, 0.2, 0.85)
                    StageText {
                        anchors.fill: parent
                        anchors.margins: appsRoot._m(10)
                        shadow: false
                        textFormat: Text.PlainText
                        text: model.name
                        wrapMode: Text.Wrap
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: Theme.pxBody
                    }
                }
                Image {
                    id: pic
                    anchors.fill: parent
                    source: model.boxart
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    smooth: true
                    mipmap: true
                    /*
                     * Twice the screen's real size, and no layer of its own (25/11/2026, Marcello:
                     * the covers «un pelo sgranate»). The layer redrew the picture at exactly its
                     * on-screen size before the mask, a second resampling, and the cover in focus is
                     * then grown by 7 % (12 % while moved) — stretching a texture already at its
                     * limit. An Image is a texture provider by itself: the mask now reads the picture
                     * (600 × 900 from Steam) at twice the size, through its mipmaps.
                     */
                    sourceSize.width: Math.round(width * Screen.devicePixelRatio * 2)
                    visible: false
                }
                Rectangle { id: picMask; anchors.fill: parent; radius: appsRoot._m(12); visible: false; layer.enabled: true }
                MultiEffect {
                    anchors.fill: parent
                    visible: pic.status === Image.Ready
                    source: pic
                    maskEnabled: true
                    maskSource: picMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }

                // LAST PLAYED, except where the order already says it (Last launched, §9.5);
                // STREAMING on the entry the host is streaming.
                Rectangle {
                    readonly property bool _streaming: model.running
                    readonly property bool _last: model.lastPlayed && ct._view.appModel
                                                  && ct._view.appModel.sortMode !== 2 && !appsRoot.searching
                    visible: _streaming || _last
                    x: appsRoot._m(8); y: appsRoot._m(8)
                    height: appsRoot._m(22)
                    width: Math.min(badgeText.implicitWidth + appsRoot._m(14), parent.width - appsRoot._m(16))
                    radius: appsRoot._m(6)
                    // The accent only for the state (G4 D6): STREAMING keeps it, Last played is the
                    // stage's dark glass with light words (S21, 03/12/2026).
                    color: _streaming ? Theme.accentFill : Qt.rgba(Theme.stageGlassTint.r, Theme.stageGlassTint.g, Theme.stageGlassTint.b, 0.88)
                    Text {
                        id: badgeText
                        anchors.centerIn: parent
                        text: parent._streaming ? qsTr("STREAMING") : qsTr("Last played")
                        color: parent._streaming ? Theme.onAccent : Theme.stageText
                        font.family: Theme.family
                        font.pixelSize: Theme.pxCaption
                        font.weight: Font.DemiBold
                        font.letterSpacing: parent._streaming ? 1.6 : 0
                    }
                }
                // Settings of its own (⚙).
                Rectangle {
                    visible: model.overridden
                    anchors.right: parent.right; anchors.bottom: parent.bottom
                    anchors.margins: appsRoot._m(8)
                    width: appsRoot._m(30); height: width; radius: width / 2
                    color: "#b0000000"
                    Image {
                        anchors.centerIn: parent
                        width: appsRoot._m(18); height: width
                        source: "qrc:/res/tune.svg"
                        sourceSize.width: width * Screen.devicePixelRatio
                        sourceSize.height: height * Screen.devicePixelRatio
                    }
                }
                // The focus: the accent around the cover (§9.6 rule 4).
                // Close around the cover (radius 12), no empty band between the two (25/11/2026: it
                // stood 5 units out).
                FocusGlow {
                    anchors.fill: parent
                    anchors.margins: -appsRoot._m(1)
                    radius: appsRoot._m(13)
                    onPicture: true
                    u: appsRoot._m(100) / 100
                    visible: ct._hot
                }
            }

            // The Grid: the name under the focused cover (all of them with Grid titles on). On the focused
            // one, as the Shelf's line (S22, 03/12/2026): «Name · 7 h 00 m total» and the store's logo.
            Row {
                id: wallCaption
                visible: ct._inWall && (ct._hot || Theme.libraryShowTitles)
                anchors.top: art.bottom
                anchors.topMargin: appsRoot._m(14)
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: appsRoot._m(8)
                readonly property string _store: ct._hot && !ct._isApp ? (appsRoot.storeMap[ct._appName] || "") : ""
            // «Name · [logo] · 7 h 00 m total» (03/12/2026): the store before the play time, as on the
            // Shelf's line.
            readonly property bool _withTime: ct._hot && ct._playtime.length > 0 && !ct._isApp
            readonly property real _room: (ct._hot && !Theme.libraryShowTitles ? ct.width * 1.7 : ct.width) - appsRoot._m(8)
            StageText {
                id: wallName
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, wallCaption._room
                                - (wallStore.visible ? wallStore.width + 2 * wallDot.width + 4 * wallCaption.spacing : 0)
                                - (wallCaption._withTime ? wallTime.implicitWidth + wallCaption.spacing : 0))
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: ct._appName
                // One line (the Grid's rows are measured with one), a size smaller before it is cut
                // (28/11/2026: «Steam Big Picture» at 1280 x 720).
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: Theme.pxCaption
                elide: Text.ElideRight
                maximumLineCount: 1
                color: ct._hot ? Theme.stageText : Theme.stageText2
                font.pixelSize: Theme.pxSmall
                font.weight: ct._hot ? Font.DemiBold : Font.Normal
            }
            StageText {
                id: wallDot
                visible: wallStore.visible || wallCaption._withTime
                anchors.verticalCenter: parent.verticalCenter
                text: "·"
                font.pixelSize: Theme.pxSmall
                font.weight: Font.DemiBold
            }
            Image {
                id: wallStore
                anchors.verticalCenter: parent.verticalCenter
                visible: source.toString().length > 0 && status === Image.Ready
                source: appsRoot._storeIcon(wallCaption._store, true)
                height: Math.round(wallName.font.pixelSize * 1.15)
                width: height
                sourceSize.width: Math.round(width * 2 * Screen.devicePixelRatio)
                sourceSize.height: Math.round(height * 2 * Screen.devicePixelRatio)
                fillMode: Image.PreserveAspectFit
            }
            StageText {
                visible: wallStore.visible && wallCaption._withTime
                anchors.verticalCenter: parent.verticalCenter
                text: "·"
                font.pixelSize: Theme.pxSmall
                font.weight: Font.DemiBold
            }
            StageText {
                id: wallTime
                visible: wallCaption._withTime
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("%1 total").arg(ct._playtime)
                font.pixelSize: Theme.pxSmall
                font.weight: Font.DemiBold
            }
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onEntered: {
                    if (appsRoot.carrying || SdlGamepadKeyNavigation.inputMode === "key") return
                    appsRoot._pointAt(ct._view, index)
                }
                onClicked: {
                    if (appsRoot.carrying) return
                    appsRoot._pointAt(ct._view, index)
                    appsRoot.launchFocused(true)
                }
            }
        }
    }

    // An entry of APPS on the Shelf: no portrait cover — a smaller tile of glass with its mark.
    Component {
        id: appTile
        Item {
            id: at
            readonly property var _view: ListView.view
            readonly property int    _appId:      model.appid
            readonly property string _appName:    model.name || ""
            readonly property bool   _running:    model.running
            readonly property string _boxArt:     String(model.boxart || "")
            readonly property bool   _overridden: model.overridden
            readonly property bool   _isApp:      model.isApp
            readonly property bool   _movable:    model.movable
            readonly property string _control:    model.control || ""
            readonly property string _playtime:   model.playtime || ""
            readonly property string _ago:        model.ago || ""

            readonly property bool _current: _view && _view.currentIndex === index
            readonly property bool _hot: _current && _view.activeFocus
            readonly property bool _lifted: _hot && appsRoot.carrying

            // 320 (S21, 03/12/2026): the name now takes the tile's width — its column was a fixed 150 and
            // cut «Steam Big Picture» and «Remote Monitor» with room to spare.
            width: appsRoot._m(320)
            height: appsRoot._m(124)
            opacity: model.hidden ? 0.45 : 1.0

            Item {
                width: parent.width
                height: appsRoot._m(104)
                y: appsRoot._m(8) + (at._lifted ? -appsRoot._m(14) : 0)
                Behavior on y { enabled: !Theme.reduceAnimations; NumberAnimation { duration: Theme.motionFast } }
                scale: at._lifted ? 1.1 : at._hot ? 1.05 : 1.0
                Behavior on scale { enabled: !Theme.reduceAnimations; NumberAnimation { duration: Theme.motionFast } }

                GlassPanel {
                    anchors.fill: parent
                    radius: appsRoot._m(16)
                    onPicture: true
                    // Flat, as the cards of 8.8.4 (26/11/2026, Marcello): its tint and hairline, no shadow under it.
                    shadow: false
                    // As full as a popup (26/11/2026, Marcello: «troppo trasparenti» on a bright
                    // wallpaper): the name and its icon read whatever the game's picture is.
                    popup: true
                }
                Row {
                    x: appsRoot._m(18)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: appsRoot._m(16)
                    Item {
                        anchors.verticalCenter: parent.verticalCenter
                        width: appsRoot._m(54); height: width
                        Image {
                            id: thumb
                            anchors.fill: parent
                            source: model.boxart
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            mipmap: true
                            sourceSize.width: Math.round(width * 2 * Screen.devicePixelRatio)
                            visible: false
                            layer.enabled: true
                        }
                        Rectangle { id: thumbMask; anchors.fill: parent; radius: appsRoot._m(10); visible: false; layer.enabled: true }
                        MultiEffect {
                            anchors.fill: parent
                            visible: thumb.status === Image.Ready
                            source: thumb
                            maskEnabled: true; maskSource: thumbMask
                            maskThresholdMin: 0.5; maskSpreadAtMin: 1.0
                        }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: at.width - appsRoot._m(18 + 54 + 16 + 18)
                        spacing: appsRoot._m(2)
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            text: model.name
                            elide: Text.ElideRight
                            color: Theme.stageText
                            font.family: Theme.family
                            font.pixelSize: Theme.pxBody
                            font.weight: Font.Medium
                        }
                        Text {
                            width: parent.width
                            visible: text.length > 0
                            elide: Text.ElideRight
                            text: model.running ? qsTr("Streaming now")
                                : model.control !== "" ? qsTr("Host control")
                                : model.ago
                            color: model.running ? Theme.accent : Theme.stageText2
                            font.family: Theme.family
                            font.pixelSize: Theme.pxSmall
                        }
                    }
                }
                // Close around the tile (radius 16), as the covers' (25/11/2026).
                FocusGlow {
                    anchors.fill: parent
                    anchors.margins: -appsRoot._m(1)
                    radius: appsRoot._m(17)
                    onPicture: true
                    u: appsRoot._m(100) / 100
                    visible: at._hot
                }
            }
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onEntered: {
                    if (appsRoot.carrying || SdlGamepadKeyNavigation.inputMode === "key") return
                    appsRoot._pointAt(at._view, index)
                }
                onClicked: {
                    if (appsRoot.carrying) return
                    appsRoot._pointAt(at._view, index)
                    appsRoot.launchFocused(true)
                }
            }
        }
    }

    // The mouse on an entry: that row (or tab) and that entry take the focus.
    function _pointAt(view, index) {
        // The APPS row is out of sight on GAMES (S21): the mouse cannot pick what it cannot see.
        if (view === appsRow && _scroll < 0.5) return
        if (view === gamesRow) section = "games"
        else if (view === appsRow) section = "apps"
        view.currentIndex = index
        view.forceActiveFocus()
    }

    // ── Small parts ──────────────────────────────────────────────────────────
    // A stop of the ring: a word, or the search's magnifier.
    component RingStop: Item {
        id: rs
        property bool on: false
        property string label: ""
        property string icon: ""
        signal clicked()
        property real _k: 1
        implicitWidth: (icon !== "" ? Math.round(52 * _k) : rsText.implicitWidth + Math.round(36 * _k))
        implicitHeight: Math.round(46 * _k)
        Rectangle {
            anchors.fill: parent
            radius: Math.round(8 * rs._k)   // a button's corner (26/11/2026), not a pill
            visible: rs.on
            color: Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.20)
            border.width: 1.5
            border.color: Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.7)
        }
        Image {
            visible: rs.icon !== ""
            anchors.centerIn: parent
            width: Math.round(24 * rs._k); height: width
            source: rs.icon
            sourceSize.width: width * Screen.devicePixelRatio
            sourceSize.height: height * Screen.devicePixelRatio
            opacity: rs.on ? 1 : 0.75
        }
        Text {
            id: rsText
            visible: rs.icon === ""
            anchors.centerIn: parent
            text: rs.label
            color: rs.on ? Theme.stageText : Theme.stageText2
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
            font.weight: Font.DemiBold
            font.letterSpacing: 1.4 * rs._k
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: rs.clicked() }
    }

    // A chip on the wallpaper: Rilievo, light words (§9.6 rule 4).
    component Chip: Item {
        id: chip
        property string label: ""
        property string icon: ""
        property bool accent: false
        property bool amber: false
        property bool selected: false   // in use (the profile): the accent tint, as on Home
        property real _k: 1
        implicitWidth: chipRow.implicitWidth + Math.round(24 * _k)
        implicitHeight: Math.round(34 * _k)
        ReliefFill {
            anchors.fill: parent
            radius: Math.round(10 * chip._k)
            onPicture: true
            selected: chip.selected
            lit: chip.accent ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.26)
               : chip.amber ? Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.22) : "transparent"
        }
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: Math.round(8 * chip._k)
            Image {
                visible: chip.icon !== ""
                anchors.verticalCenter: parent.verticalCenter
                width: Math.round(19 * chip._k); height: width
                source: chip.icon
                sourceSize.width: width * Screen.devicePixelRatio
                sourceSize.height: height * Screen.devicePixelRatio
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: chip.label
                color: chip.amber ? Theme.warning : Theme.stageText
                font.family: Theme.family
                font.pixelSize: Theme.pxSmall
                font.weight: Font.Medium
            }
        }
    }

    // ═════════════════════════════════════════════════════════════════════════
    // Dialogs
    // ═════════════════════════════════════════════════════════════════════════
    NavigableMessageDialog {
        id: quitAppDialog
        property var model: null
        property string appName: ""
        property url boxArt: ""
        property bool segueToStream: false
        property string nextAppName: ""
        property string nextBoxArt: ""
        property int nextAppId: 0
        // S24 (Marcello, 03/12/2026): the title the action and its object; on a swap the game that starts.
        // The names come from the host: ‹ cannot open a tag (8.5.0, security review).
        readonly property string _quitName: String(appName).replace(/</g, "‹")
        readonly property string _nextName: String(nextAppName).replace(/</g, "‹")
        headerText: segueToStream ? qsTr("Play %1").arg(_nextName) : qsTr("Quit %1").arg(_quitName)
        text: segueToStream ? qsTr("%1 closes first · unsaved progress is lost").arg(_quitName)
                            : qsTr("Unsaved progress will be lost")
        standardButtons: Dialog.Ok | Dialog.Cancel
        acceptText: segueToStream ? qsTr("Quit and play") : qsTr("Quit")
        affirmativeIsDanger: true
        appShell: appsRoot.appShell

        property bool _devOnly: false
        function quitApp() {
            if (_devOnly) { _devOnly = false; return }
            var m = model ? model : appsRoot.gamesModel
            // The game to launch next, found by id now (6.3.1): gone = nothing is quit.
            var nextIndex = -1
            if (segueToStream) {
                nextIndex = m.indexOfAppId(nextAppId)
                if (nextIndex < 0) {
                    console.warn("[quit] " + nextAppName + " is no longer on this host — nothing quit")
                    return
                }
            }
            var component = Qt.createComponent("QuitSegue.qml")
            var params = {
                "appName": appName,
                "boxArt": boxArt,
                "hostName": appsRoot.hostName,
                "quitRunningAppFn": function() { m.quitRunningApp() },
                "onQuitSucceededFn": function() {
                    if (appsRoot.appShell)
                        appsRoot.appShell.noteStreamEnded(appsRoot.computerIndex, appsRoot.hostName)
                }
            }
            if (segueToStream) {
                params.nextAppName = nextAppName
                params.nextBoxArt  = nextBoxArt
                params.nextSession = m.createSessionForApp(nextIndex)
                params.nextSessionEndedFn = function() {
                    if (appsRoot.appShell)
                        appsRoot.appShell.noteStreamEnded(appsRoot.computerIndex, appsRoot.hostName)
                }
            } else {
                params.nextAppName = null
                params.nextSession = null
            }
            stackView.push(component.createObject(stackView, params))
        }

        onAccepted: quitApp()
        onClosed: appsRoot.focusLibrary()
    }

    // A 410 from the host: Yes relaunches the same entry, found again by id.
    NavigableMessageDialog {
        id: hostNoticeDialog
        property bool confirm: false
        property int appId: 0
        property string appName: ""
        property bool _devOnly: false
        // S25 (03/12/2026): the entry's name as the title, the host's words under it (they are the
        // host's, never rewritten), the status bar; «Open again» | Cancel when the host asks to confirm.
        headerText: String(appName).replace(/</g, "‹")
        standardButtons: confirm ? (Dialog.Ok | Dialog.Cancel) : Dialog.Ok
        acceptText: confirm ? qsTr("Open again") : ""
        appShell: appsRoot.appShell
        onAccepted: {
            if (_devOnly) { _devOnly = false; return }
            if (!confirm) return
            if (!appsRoot._selectAnywhere(appId)) return
            appsRoot.launchFocused(true)
        }
        onClosed: appsRoot.focusLibrary()
    }

}
