import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts
import QtQuick.Window 2.2

import Theme 1.0
import SdlGamepadKeyNavigation 1.0
import SystemProperties 1.0
import StreamingPreferences 1.0
import AppUpdate 1.0

/*
 * ── The host section (StreamLight 8.0) ───────────────────────────────────────────────────
 *
 * Opened by StreamTweak's mark on the host card. Everything here stays ON THE HOST — the data,
 * the work, the service — and this page is the everyday window onto it from the couch.
 * StreamTweak keeps on the host what is set up once. Plan: docs/streamlight-8.0-streamtweak-
 * 10.0-plan.md, in this repository and in StreamTweak's.
 *
 * Tabs: Dashboard, Sessions (SessionsTab.qml), Library (LibraryTab.qml, with Sync and restart),
 * Apps, NVIDIA Sentinel (only on a host with an NVIDIA GPU), Setup.
 *
 * What travels on the bridge (StreamTweak 10.0.0): one read per tab — DASHBOARD, APPS, NVIDIA
 * (STATS for the row of numbers went in 9.0.0) — and three writes, all switches: SETAUDIO, SETAPP <id>,
 * SETSENTINEL. No path and no command line ever leaves this device. A write needs the device's
 * Host management permission on the host; without it every switch here is greyed and the page
 * says where to grant it.
 *
 * Without StreamTweak at work for this host — switched off, not found, older than 10.0, pending,
 * denied, offline — every tab is still there to look at, greyed, with one line on why at the top
 * and the way to Setup; the section opens on Setup then (21/10/2026).
 */
FocusScope {
    id: root
    anchors.fill: parent
    focus: true

    property var    computerModel: null
    property string hostUuid: ""
    property string hostName: ""
    property var    home: null          // HomeScreen: the host's live record and its actions
    property var    appShell: null

    // The host's row, read back from its uuid whenever the list moves (6.3.1).
    readonly property int hostIndex:
        (computerModel && computerModel.layoutRevision >= 0 && hostUuid.length)
            ? computerModel.indexOfUuid(hostUuid) : -1

    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }

    // StreamTweak's version (CAPS ver=, "x.y.z") is at least `min`. False when unknown.
    function _versionAtLeast(ver, min) {
        if (!ver) return false
        var a = ver.split("."), b = min.split(".")
        for (var i = 0; i < b.length; i++) {
            var x = parseInt(a[i] || "0"), y = parseInt(b[i])
            if (x !== y) return x > y
        }
        return true
    }

    // The whole width, like Settings (21/10/2026): the margins of Settings, and the content laid
    // out in columns so a label and its value stay close — numbers in a row of five, cards in
    // rows of three — fewer of them as the window narrows.
    readonly property int _side: _px(30)
    // Room kept around the cards inside the scrolling view, for their shadows (23/11/2026): the
    // view clips, and cards flush with its edges had their shadows cut straight at the sides.
    readonly property int _shadowPad: _px(24)
    // ⚠️ In design units (width / _u), not against _px(): everything here grows with the window,
    // so a threshold in scaled pixels grows with it and is never reached — at 4K and 150 % the
    // numbers sat on three columns however wide the screen (21/10/2026).
    readonly property real _designW: width / _u

    // ── The host as the card sees it ───────────────────────────────────────────────────
    // Home's own record (auth, link, online…), re-read every second: the section must follow
    // an approval arriving, a link changing, the host going away — exactly as the card does.
    property var host: null
    function _refreshHost() { host = home ? home.hostRecordFor(hostUuid) : null }

    readonly property string _auth: host ? host.auth : ""
    // A server restart asked from the Library tab takes the host off Moonlight's polls for a
    // minute: the section knows why and keeps its tabs, rather than greying itself as offline.
    readonly property bool   _online: (host ? host.online === true || !!host.serverRestart : false) || libraryTab.holdOnline
    readonly property bool   _access: _online && _auth === "authorized"
    // The tabs that read the host need StreamTweak 10.0.0 too; without it they are greyed.
    readonly property bool   _full: !_devLocked && _access && !!host && host.hostSection === true && host.stEnabled !== false
    // S42 capture hooks: a tab by key, and the greyed state drawn without touching the host.
    property bool _devLocked: false
    function devTab(key) {
        for (var i = 0; i < _tabs.length; i++) if (_tabs[i].key === key) { tabBar.currentIndex = i; return }
    }
    function devLocked(state) { _devLocked = state === "on" }
    // Capture hook (S48): the Setup tab as it reads with StreamTweak missing ("missing") or behind
    // the latest release ("behind", as 10.3.0) — nothing is asked of the host; "" puts it back.
    property string _devSetup: ""
    function devSetup(state) {
        _devSetup = state === "off" ? "" : state
        setupPage.presence = state === "missing" ? "missing" : "found"
    }
    // Capture hook (S45): the Apps tab with a made-up list — nothing is sent to the host, the rows
    // are drawn read-only (live false) so a stray A changes nothing.
    property var _devApps: null
    function devApps(state) {
        _devApps = state === "on" ? [
            { id: "d1", name: "Discord", managed: true, found: true, icon: "" },
            { id: "d2", name: "OneDrive", managed: false, found: true, icon: "" },
            { id: "d3", name: "Wallpaper Engine", managed: true, found: false, icon: "" } ] : null
    }

    // ── What the host answered ─────────────────────────────────────────────────────────
    property var dash:  ({})
    property var apps:  ({})
    property var nv:    ({})
    property bool _dashLoaded: false
    property bool _appsLoaded: false
    property bool _nvLoaded:   false
    // UPDATESTATE: {"pending": bool}, updates waiting for a restart on the host. Empty when unknown.
    property var upd: ({})
    // HUESYNC (8.4.0, StreamTweak 10.1.0): the bridge's areas, who streams to them, the host's
    // Hue Sync and the rules. SECURITY.md of StreamTweak, "Hue Sync (10.1.0)".
    property var hue: ({})
    property bool _hueLoaded: false
    // The host half of the Hue Sync tab needs StreamTweak 10.1.0; taking the lights back on this
    // device needs nothing from the host, so the tab is listed for every host.
    readonly property bool _hueOk: _full && _versionAtLeast(host && host.hostVersion ? host.hostVersion : "", "10.1.0")

    // Host management for THIS device, as the last reply said. Unknown counts as no: a switch
    // that turns out to be refused is worse than one that waits a second to light up.
    readonly property bool hostManagement:
        dash.host_management === true || apps.host_management === true || nv.host_management === true

    // Writes not yet confirmed by a fresh read, so a switch does not flick back while the host
    // applies it: key → value.
    property var _pending: ({})
    property var _pendingAt: ({})
    function _shown(key, value) { return _pending[key] !== undefined ? _pending[key] : value }

    // The row of numbers that opened the Dashboard (GPU load and temperature, VRAM, CPU, RAM, from
    // STATS) went in 9.0.0 — Marcello, 25/11/2026: «piuttosto inutile». The host still answers
    // STATS: the in-stream overlay reads it.

    // ── Tabs ───────────────────────────────────────────────────────────────────────────
    // Every tab is always listed; without StreamTweak at work they are greyed (`dim`) but can be
    // visited, and say why at the top. NVIDIA Sentinel follows the host's answer once there is
    // one, and before that the GPU the pairing reported — kept when that is unknown.
    readonly property bool _nvidiaHost: _dashLoaded ? dash.nvidia === true
        : !(host && host.gpuModel) || String(host.gpuModel).toUpperCase().indexOf("NVIDIA") >= 0
    readonly property var _tabs: {
        var d = !_full
        var t = [ { key: "dashboard", label: qsTr("Dashboard"), dim: d },
                  { key: "sessions",  label: qsTr("Sessions"),  dim: d },
                  { key: "library",   label: qsTr("Library"),   dim: d },
                  { key: "apps",      label: qsTr("Apps"),      dim: d } ]
        if (_nvidiaHost) t.push({ key: "nvidia", label: qsTr("NVIDIA Sentinel"), dim: d })
        t.push({ key: "hue", label: qsTr("Hue Sync"), dim: !_hueOk })
        t.push({ key: "setup", label: qsTr("Setup") })
        return t
    }
    readonly property string _tab: tabBar.currentIndex >= 0 && tabBar.currentIndex < _tabs.length
                                   ? _tabs[tabBar.currentIndex].key : "dashboard"
    // Hue Sync is greyed on a host before StreamTweak 10.1.0 too, with its own reason.
    readonly property bool _dimTab: (!_full && _tab !== "setup") || (_tab === "hue" && !_hueOk)
    function _setupIndex() { return _tabs.length - 1 }

    // Why the greyed tabs have nothing to show, in one line — the same states as Setup's.
    readonly property string _lockReason: {
        if (_devLocked)                       return qsTr("%1 is offline").arg(hostName)
        if (_full && _tab === "hue")          return qsTr("Hue Sync needs StreamTweak 10.1 on %1").arg(hostName)
        if (!_online)                         return qsTr("%1 is offline").arg(hostName)
        if (setupPage.presence === "missing") return qsTr("StreamTweak is not reachable on %1").arg(hostName)
        if (host && host.stEnabled === false) return qsTr("StreamTweak is off for %1 on this device").arg(hostName)
        if (_auth === "pending")              return qsTr("Waiting for approval on the host")
        if (_auth === "denied")               return qsTr("Access denied on the host")
        if (_auth === "authorized" && host && host.hostSection !== true)
                                              return qsTr("These tabs need StreamTweak 10.0 on the host")
        if (setupPage.presence === "")        return qsTr("Checking for StreamTweak on %1…").arg(hostName)
        return qsTr("Connecting to StreamTweak…")
    }

    // The section opens on Setup when the other tabs would be greyed: decided once, on the
    // first record of the host (bindings settle first, hence callLater).
    property bool _openingDecided: false
    // The tab asked for by whoever opened the section (the Guide's lessons), "" = the first.
    property string openOn: ""
    onHostChanged: if (!_openingDecided && host) {
        _openingDecided = true
        Qt.callLater(function() {
            if (!root._full) { tabBar.currentIndex = root._setupIndex(); return }
            for (var i = 0; i < root._tabs.length; i++)
                if (root._tabs[i].key === root.openOn) tabBar.currentIndex = i
        })
    }
    onHomeChanged: _refreshHost()
    // StreamTweak arriving or leaving while a tab is up moves the line on top in or out: the
    // focus follows, so the pad is never left on something that went away.
    on_DimTabChanged: Qt.callLater(function() { if (root.activeFocus) root.focusFirst() })

    // ── Requests ───────────────────────────────────────────────────────────────────────
    function _ask(verb) {
        if (!computerModel || hostIndex < 0 || !_full) return
        computerModel.requestHostSection(hostIndex, verb)
    }
    function _set(key, command, value) {
        if (!computerModel || hostIndex < 0) return
        var p = Object.assign({}, _pending); p[key] = value; _pending = p
        var t = Object.assign({}, _pendingAt); t[key] = Date.now(); _pendingAt = t
        computerModel.setHostSetting(hostIndex, command)
    }
    // A read clears the writes it can already reflect: those sent more than a moment ago. A
    // poll that crosses a write in flight would otherwise flick the switch back for a second.
    function _clearPending(prefix) {
        var p = {}, now = Date.now()
        for (var k in _pending)
            if (k.indexOf(prefix) !== 0 || now - (_pendingAt[k] || 0) < 1200) p[k] = _pending[k]
        _pending = p
    }

    Connections {
        target: root.computerModel
        function onHostSectionReceived(idx, verb, data) {
            if (idx !== root.hostIndex) return
            if (verb === "DASHBOARD") {
                root.dash = data; root._dashLoaded = true; root._clearPending("audio")
            } else if (verb === "APPS") {
                root.apps = data; root._appsLoaded = true; root._clearPending("app:")
            } else if (verb === "UPDATESTATE") {
                root.upd = data
            } else if (verb === "NVIDIA") {
                root.nv = data; root._nvLoaded = true; root._clearPending("sentinel")
            } else if (verb === "HUESYNC") {
                root.hue = data; root._hueLoaded = true; root._clearPending("hue")
            }
        }
        function onHostSettingResult(idx, command, reply) {
            if (idx !== root.hostIndex) return
            if (reply !== "OK") {
                root.appShell && root.appShell.notice(root._refusal(reply))
                root._pending = ({})
            }
            // Read the tab back either way: the host is the only source of truth, and a write
            // it applied on its UI thread shows up a moment later.
            settleTimer.verb = command.indexOf("SETAPP") === 0 ? "APPS"
                             : command.indexOf("SETSENTINEL") === 0 ? "NVIDIA"
                             : (command.indexOf("SETHUE") === 0 || command === "HUEPAIR") ? "HUESYNC" : "DASHBOARD"
            settleTimer.restart()
        }
    }

    function _refusal(reply) {
        if (reply === "ERR_NO_MANAGEMENT")
            return qsTr("This device has no Host management on %1 · turn it on in StreamTweak, under Setup › Clients").arg(hostName)
        if (reply === "ERR_NO_PROFILE")  return qsTr("Save your profile first: Save current as my profile, in StreamTweak on the host")
        if (reply === "ERR_UNKNOWN_APP") return qsTr("That app is no longer in the host's list")
        if (reply === "ERR_UNSUPPORTED") return qsTr("The host cannot do that")
        if (reply === "ERR_BUSY")        return qsTr("Pairing is already under way")
        if (reply === "ERR_NO_BRIDGE")   return qsTr("No Hue bridge found on %1's network").arg(hostName)
        if (reply === "")                return qsTr("%1 did not answer").arg(hostName)
        return qsTr("%1 refused the change").arg(hostName)
    }

    Timer {
        id: settleTimer
        property string verb: "DASHBOARD"
        interval: 500
        onTriggered: root._ask(verb)
    }

    // The host's record, every second.
    Timer {
        interval: 1000; repeat: true; running: true; triggeredOnStart: true
        onTriggered: root._refreshHost()
    }
    // The rest of the Dashboard every few seconds: streaming state and spatial audio change
    // slowly, and the audio read enumerates devices on the host.
    Timer {
        interval: 5000; repeat: true; triggeredOnStart: true
        running: root._full
        onTriggered: { root._ask("DASHBOARD"); root._ask("UPDATESTATE") }
    }
    Timer {
        interval: 10000; repeat: true; triggeredOnStart: true
        running: root._full && root._tab === "apps"
        onTriggered: root._ask("APPS")
    }
    Timer {
        interval: 10000; repeat: true; triggeredOnStart: true
        running: root._full && root._tab === "nvidia"
        onTriggered: root._ask("NVIDIA")
    }
    // Who has the lights changes in a second: every 3 s, only while the tab is on screen (the
    // host reads the bridge at most once in 3 s however many clients ask).
    Timer {
        interval: 3000; repeat: true; triggeredOnStart: true
        running: root._hueOk && root._tab === "hue"
        onTriggered: root._ask("HUESYNC")
    }

    // ── Keys ───────────────────────────────────────────────────────────────────────────
    // LB/RB (F16/F17) and PgUp/PgDn switch tabs, wrapping as in Settings. Up/Down walk the
    // controls of the tab in order; A (Return) or Space flips the focused switch. B/Esc is left
    // to the shell, which goes back to the hosts.
    Keys.onPressed: function(event) {
        // Y (S): Settings, as the status bar says (Y on the pad reaches main.qml by itself).
        if ((event.key === Qt.Key_Y || event.key === Qt.Key_S) && event.modifiers === Qt.NoModifier) {
            if (root.appShell) root.appShell.openSettings()
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_PageUp || event.key === Qt.Key_F16) {
            tabBar.cycle(-1); event.accepted = true
        } else if (event.key === Qt.Key_PageDown || event.key === Qt.Key_F17) {
            tabBar.cycle(1); event.accepted = true
        } else if (event.key === Qt.Key_Down) {
            event.accepted = root._moveFocus(1)
        } else if (event.key === Qt.Key_Up) {
            event.accepted = root._moveFocus(-1)
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            // Only an Off/On strip (a SegmentedSelector, which has `labels`): a button takes its
            // own Return and Space before they get here.
            var f = Window.activeFocusItem
            if (f && f.labels !== undefined && f.checked !== undefined && f.enabled) {
                f.toggled(!f.checked)
                event.accepted = true
            }
        }
    }

    // The focusable controls of the current tab, in reading order.
    function _focusables() {
        var page = _tab === "apps" ? appsPage : _tab === "nvidia" ? nvPage
                 : _tab === "hue" ? huePage : _tab === "setup" ? setupPage : dashPage
        var out = _dimTab ? [ lockRow.button ] : []
        function walk(item) {
            if (!item || !item.visible) return
            if (item.activeFocusOnTab === true && item.enabled) { out.push(item); return }
            for (var i = 0; i < item.children.length; i++) walk(item.children[i])
        }
        walk(page)
        return out
    }
    /*
     * One D-pad step. Most of this page is text — the numbers, the saved profile's long list —
     * with a control here and there, so moving only from control to control left everything
     * between them out of reach of the pad, and a press past the last control did nothing
     * (20/10/2026). Now a step goes to the next control when it is on screen or one step away,
     * and otherwise scrolls the page by most of a screen towards it — or towards the end, when
     * there is no control left that way.
     */
    function _scrollBy(dy) {
        var maxY = Math.max(0, contentFlick.contentHeight - contentFlick.height)
        var y = Math.max(0, Math.min(maxY, contentFlick.contentY + dy))
        if (Math.abs(y - contentFlick.contentY) < 1) return false
        contentFlick.contentY = y
        return true
    }
    function _moveFocus(dir) {
        var list = _focusables()
        var cur = Window.activeFocusItem
        var at = -1
        for (var i = 0; i < list.length; i++) {
            var p = cur
            while (p) { if (p === list[i]) { at = i; break } p = p.parent }
            if (at >= 0) break
        }
        var next = at < 0 ? (dir > 0 ? 0 : list.length - 1) : at + dir
        var step = Math.round(contentFlick.height * 0.6)
        if (next >= 0 && next < list.length) {
            var it = list[next]
            var r = it.mapToItem(contentFlick.contentItem, 0, 0, it.width, it.height)
            var top = contentFlick.contentY, bottom = top + contentFlick.height
            var reachable = dir > 0 ? (r.y + r.height <= bottom + step) : (r.y >= top - step)
            if (reachable) { it.forceActiveFocus(); return true }
        }
        _scrollBy(dir * step)
        return true
    }
    // The control a menu was opened from: the page gets the focus when a popup leaves, and would
    // start again from the first one (9.5.0).
    property Item _returnTo: null
    function focusFirst() {
        if (_returnTo) {
            var back = _returnTo
            _returnTo = null
            back.forceActiveFocus()
            return
        }
        // A greyed tab: its controls are disabled, the way to Setup is the one thing to press.
        if (_dimTab) { lockRow.button.forceActiveFocus(); return }
        // Sessions holds its own cursor (list, timeline): the tab takes the focus as a whole.
        if (_tab === "sessions") { sessionsTab.forceActiveFocus(); return }
        if (_tab === "library") { libraryTab.forceActiveFocus(); return }
        var list = _focusables()
        if (list.length) list[0].forceActiveFocus()
        else contentFlick.forceActiveFocus()
    }

    onActiveFocusChanged: if (activeFocus) Qt.callLater(focusFirst)

    // ── Pieces ─────────────────────────────────────────────────────────────────────────

    // A card: the same surface as the cards of Settings. `icon` names a picture in res/ drawn
    // before the title — "net" gives net.svg in Dark and net_dark.svg in Light; `winMark` draws
    // the Windows mark instead, the one Options and the Power dialog use.
    component Card: Rectangle {
        id: card
        default property alias content: inner.data
        property string title: ""
        property string icon: ""
        property bool winMark: false
        readonly property bool isCard: true
        width: parent ? parent.width : 0
        implicitHeight: inner.implicitHeight + Math.round(32 * Theme.uiScale)
        height: implicitHeight
        radius: Math.round(18 * Theme.uiScale)
        // 9.0.0 (plan phase 3 bis, Settings' scheme): a card of glass, no grey border.
        color: "transparent"
        GlassPanel {
            z: -1
            anchors.fill: parent
            radius: card.radius
            // Flat, as the cards of 8.8.4 (26/11/2026, Marcello): its tint and hairline, no shadow under it.
            shadow: false
        }
        Column {
            id: inner
            x: Math.round(20 * Theme.uiScale)
            y: Math.round(16 * Theme.uiScale)
            width: parent.width - Math.round(40 * Theme.uiScale)
            spacing: Math.round(4 * Theme.uiScale)
            Row {
                visible: card.title.length > 0
                spacing: Math.round(10 * Theme.uiScale)
                height: Math.round(30 * Theme.uiScale)
                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: card.icon.length > 0
                    width: Math.round(20 * Theme.uiScale); height: width
                    source: card.icon.length ? "qrc:/res/" + card.icon + (Theme.light ? "_dark" : "") + ".svg" : ""
                    sourceSize.width: 64; sourceSize.height: 64
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
                Grid {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: card.winMark
                    columns: 2
                    spacing: Math.round(2 * Theme.uiScale)
                    Repeater {
                        model: ["#6CD2FE", "#4ACFFF", "#38C0FF", "#20AEFF"]
                        Rectangle {
                            width: Math.round(8 * Theme.uiScale); height: width
                            color: modelData
                        }
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.title
                    color: Theme.text2
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    font.bold: true     // in capitals (9.4.0), as Settings' section titles (G5 D6)
                    font.capitalization: Font.AllUppercase; font.letterSpacing: Theme.uiScale
                }
            }
        }
    }

    // A line of text in a card.
    component Line: Text {
        property bool dim: false
        width: parent ? parent.width : 0
        wrapMode: Text.WordWrap
        color: dim ? Theme.text2 : Theme.text
        font.family: Theme.family
        font.pixelSize: dim ? Theme.pxSmall : Theme.pxBody
    }

    // Settings' row: a title in bold and its hint on the left, the control on the right, 58 tall.
    // SwitchRow's control is an Off/On strip — the focusable item the D-pad walks to. `iconData`
    // is a base64 PNG (an app's icon) drawn before the title.
    component SwitchRow: Item {
        id: sr
        property string title: ""
        property string hint: ""
        property string iconData: ""
        property string since: ""       // the release that brought it, for its NEW
        property bool checked: false
        property bool live: true
        signal toggled(bool value)
        width: parent ? parent.width : 0
        implicitHeight: Math.max(texts.implicitHeight, sel.height, Math.round(58 * Theme.uiScale))
        height: implicitHeight
        Image {
            id: appIcon
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            visible: sr.iconData.length > 0
            width: visible ? Math.round(32 * Theme.uiScale) : 0
            height: width
            source: sr.iconData.length ? "data:image/png;base64," + sr.iconData : ""
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
        }
        Column {
            id: texts
            anchors.left: appIcon.right
            anchors.leftMargin: appIcon.visible ? Math.round(14 * Theme.uiScale) : 0
            anchors.right: sel.left
            anchors.rightMargin: Math.round(16 * Theme.uiScale)
            anchors.verticalCenter: parent.verticalCenter
            spacing: Math.round(3 * Theme.uiScale)
            Row {
                width: parent.width
                spacing: Math.round(8 * Theme.uiScale)
                Text {
                    width: Math.min(implicitWidth, parent.width - (srNew.visible ? srNew.width + parent.spacing : 0))
                    wrapMode: Text.WordWrap
                    text: sr.title
                    color: Theme.text
                    font.family: Theme.family
                    font.pixelSize: Theme.pxBody
                    font.bold: true
                }
                NewBadge { id: srNew; since: sr.since; anchors.verticalCenter: parent.verticalCenter }
            }
            Text {
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.WordWrap
                text: sr.hint
                color: Theme.text2
                font.family: Theme.family
                font.pixelSize: Theme.pxSmall
            }
        }
        OnOffSelector {
            id: sel
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            checked: sr.checked
            enabled: sr.live
            opacity: sr.live ? 1.0 : 0.45
            onToggled: function(value) { sr.toggled(value) }
        }
        // ⚠️ No focus ring of our own: SegmentedSelector draws its focus as its own 3 px border,
        // and a second ring here showed as a double outline (20/10/2026).
    }

    // The same row with a button on the right. S46 (08/12/2026, Marcello): the app's one button
    // (DialogButton, as About, S41, and Library, S44) — it was Settings' PillButton, drawn as a
    // segment of a strip. One change here moves NVIDIA, Hue Sync, Setup and the greyed card's Open Setup.
    component ButtonRow: Item {
        id: br
        property string title: ""
        property string hint: ""
        property string buttonText: ""
        property string prompt: ""
        property bool live: true
        readonly property alias button: pill
        signal activated()
        width: parent ? parent.width : 0
        implicitHeight: Math.max(btexts.implicitHeight, pill.height, Math.round(58 * Theme.uiScale))
        height: implicitHeight
        Column {
            id: btexts
            anchors.left: parent.left
            anchors.right: pill.left
            anchors.rightMargin: Math.round(16 * Theme.uiScale)
            anchors.verticalCenter: parent.verticalCenter
            spacing: Math.round(3 * Theme.uiScale)
            Text {
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.WordWrap
                text: br.title
                color: Theme.text
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                font.bold: true
            }
            Text {
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.WordWrap
                text: br.hint
                color: Theme.text2
                font.family: Theme.family
                font.pixelSize: Theme.pxSmall
            }
        }
        DialogButton {
            id: pill
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: br.buttonText
            prompt: br.prompt
            affirmative: true
            enabled: br.live
            onActivated: br.activated()
        }
    }

    // A label and a value on one line — Settings' row with a value where the control would be.
    component Pair: Item {
        property string label: ""
        property string value: ""
        width: parent ? parent.width : 0
        implicitHeight: Math.max(l.implicitHeight, v.implicitHeight, Math.round(44 * Theme.uiScale))
        height: implicitHeight
        Text {
            id: l
            anchors.left: parent.left
            anchors.right: v.left
            anchors.rightMargin: Math.round(12 * Theme.uiScale)
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: parent.label
            color: Theme.text
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
            font.bold: true
        }
        Text {
            id: v
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width * 0.6)
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignRight
            text: parent.value
            color: Theme.text2
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
        }
    }

    // ── Header ─────────────────────────────────────────────────────────────────────────
    Item {
        id: header
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: root._px(24)
        anchors.leftMargin: root._side
        anchors.rightMargin: root._px(30)
        // 56: below the shell's clock, as in Settings.
        height: root._px(56)

        Row {
            id: headerRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: root._px(14)
            Image {
                anchors.verticalCenter: parent.verticalCenter
                width: root._px(38); height: root._px(38)
                source: "qrc:/res/streamtweak_logo.png"
                sourceSize.width: 128; sourceSize.height: 128
                fillMode: Image.PreserveAspectFit
                smooth: true; mipmap: true
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("StreamTweak")
                color: Theme.text
                font.family: Theme.family
                font.pixelSize: Theme.pxH1
                font.bold: true
                font.capitalization: Font.AllUppercase; font.letterSpacing: 2 * Theme.uiScale
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: root._px(3)
                text: root.hostName
                color: Theme.text2
                font.family: Theme.family
                font.pixelSize: Theme.pxTitle
            }
        }
    }

    // ── Tabs ───────────────────────────────────────────────────────────────────────────
    // S42 (08/12/2026, Marcello): on the title's row; never over the logo and the host's name,
    // which may be long. S54 (09/12/2026, Marcello): centred in the room between the host's name
    // and the clock, as Home's strip and the host page's ring — not on the window, which left an
    // empty band on the right.
    SectionTabBar {
        id: tabBar
        readonly property real _leftEdge: header.x + headerRow.x + headerRow.width
        readonly property real _rightEdge: root.appShell ? root.appShell.statusClusterLeft
                                                         : root.width - root._px(190)
        anchors.verticalCenter: header.verticalCenter
        x: Math.round((_leftEdge + _rightEdge) / 2 - width / 2)
        width: Math.max(root._px(300), _rightEdge - _leftEdge - 2 * root._px(24))
        height: root._px(48)
        u: root._u
        tabs: root._tabs
        onCurrentIndexChanged: {
            tabSlide.to(currentIndex)
            contentFlick.contentY = 0
            Qt.callLater(root.focusFirst)
        }
    }

    // The line on top of a greyed tab: why it is empty, and the way to Setup. Outside the page,
    // so it stays at full strength while the page under it is dimmed.
    Card {
        id: lockCard
        anchors.top: tabBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: root._side
        anchors.rightMargin: root._side
        anchors.topMargin: root._px(16)
        visible: root._dimTab
        title: qsTr("Not available")
        ButtonRow {
            id: lockRow
            title: root._lockReason
            // On the Hue Sync tab one thing still works without the host: see huePage.
            hint: root._tab === "hue" ? qsTr("Taking the lights back still works from this device") : ""
            buttonText: qsTr("Open Setup")
            onActivated: tabBar.currentIndex = root._setupIndex()
        }
    }

    PadScroll { flick: contentFlick }

    // The Sessions tab: a list and a report side by side that fill the page, so it stands beside
    // the scrolling column of the other tabs rather than inside it.
    SessionsTab {
        id: sessionsTab
        appShell: root.appShell
        anchors.top: lockCard.visible ? lockCard.bottom : tabBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: root._side
        anchors.rightMargin: root._side
        anchors.topMargin: root._px(16)
        anchors.bottomMargin: root._px(20)
        visible: root._tab === "sessions"
        shown: visible && root._full
        available: root._full
        enabled: root._full
        computerModel: root.computerModel
        hostIndex: root.hostIndex
        hostName: root.hostName
        // 8.2.0: delete a session — Host management, and a host that knows DELETESESSION.
        canDelete: root.hostManagement
                   && root._versionAtLeast(root.host && root.host.hostVersion ? root.host.hostVersion : "", "10.0.6")
        opacity: tabSlide.opacity * (root._full ? 1 : 0.4)
        transform: tabSlide.shift
    }

    // The status bar's prompts while Sessions is up: its own, as the pad does different things
    // in its list, its timeline and its compare view. AppShell reads these (currentPage 3) and
    // hands a click on one of them back here.
    // The Library tab: the server's board and one shelf of covers, the same way beside the column.
    LibraryTab {
        id: libraryTab
        appShell: root.appShell
        anchors.top: lockCard.visible ? lockCard.bottom : tabBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: root._side
        anchors.rightMargin: root._side
        anchors.topMargin: root._px(16)
        anchors.bottomMargin: root._px(20)
        visible: root._tab === "library"
        shown: visible && root._full
        available: root._full
        enabled: root._full
        computerModel: root.computerModel
        hostIndex: root.hostIndex
        hostName: root.hostName
        opacity: tabSlide.opacity * (root._full ? 1 : 0.4)
        transform: tabSlide.shift
    }

    readonly property var barHints: _full && _tab === "sessions" ? sessionsTab.barHints
                                  : _full && _tab === "library" ? libraryTab.barHints : _tabHints
    // S45 (08/12/2026, G1 D8: a prompt only when it is true): A is printed only with the focus on
    // a control of this page — «Change» on an Off/On strip, the button's own word on a button —
    // and never on a tab where A does nothing (an empty Apps, the Dashboard's figures).
    readonly property var _tabHints: {
        var f = Window.activeFocusItem
        var a = ""
        if (f && f.enabled && f.visible && root._within(f)) {
            if (f.labels !== undefined && f.checked !== undefined) a = qsTr("Change")
            else if (f.prompt) a = f.prompt
            else if (typeof f.text === "string" && f.text.length > 0) a = f.text
        }
        var l = []
        if (a.length > 0) l.push({ btn: "A", key: "Enter", act: a, kind: "change" })
        l.push({ btn: "LB", key: "PgUp", act: "", kind: "prevTab" },
               { btn: "RB", key: "PgDn", act: qsTr("Tab"), kind: "nextTab" },
               { btn: "Y", key: "Y", act: qsTr("Settings"), kind: "settings" },
               { btn: "B", key: "Esc", act: qsTr("Back"), kind: "back" })
        return l
    }
    // S47: a control that hides while it holds the focus keeps it in Qt — the Hue tab's Pair
    // button, shown until the host answers «paired», kept it unseen and A would have paired again.
    // The focus moves on to the first control on screen.
    readonly property bool _focusHidden: {
        var f = Window.activeFocusItem
        return !!f && f !== root && root._within(f) && !f.visible
    }
    on_FocusHiddenChanged: if (_focusHidden) Qt.callLater(root.focusFirst)
    function _within(it) {
        for (var p = it; p; p = p.parent) if (p === root) return true
        return false
    }
    function barAction(kind) {
        if (!_full) return
        if (_tab === "sessions") sessionsTab.barAction(kind)
        else if (_tab === "library") libraryTab.barAction(kind)
    }
    TabSlide { id: tabSlide }

    Flickable {
        id: contentFlick
        anchors.top: lockCard.visible ? lockCard.bottom : tabBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: root._side - root._shadowPad
        anchors.rightMargin: root._side - root._shadowPad
        anchors.topMargin: root._px(16)
        anchors.bottomMargin: root._px(20)
        visible: root._tab !== "sessions" && root._tab !== "library"
        clip: true
        boundsBehavior: Flickable.OvershootBounds
        contentWidth: width
        contentHeight: (root._tab === "apps" ? appsPage : root._tab === "nvidia" ? nvPage
                       : root._tab === "hue" ? huePage : root._tab === "setup" ? setupPage : dashPage).height
                       + root._shadowPad
        Keys.forwardTo: [root]

        // Keep the focused control in view as the D-pad walks.
        property Item focusItem: Window.activeFocusItem
        onFocusItemChanged: {
            if (!focusItem) return
            var p = focusItem, inside = false
            while (p) { if (p === contentFlick) { inside = true; break } p = p.parent }
            if (!inside) return
            // The whole card when it fits, so its title is not left cut off above the control;
            // the control alone when the card is taller than the view.
            var target = focusItem, q = focusItem
            while (q) {
                if (q.isCard === true) {
                    if (q.height + root._px(48) <= height) target = q
                    break
                }
                q = q.parent
            }
            var r = target.mapToItem(contentFlick.contentItem, 0, 0, target.width, target.height)
            var m = root._px(24)
            if (r.y - m < contentY) contentY = Math.max(0, r.y - m)
            else if (r.y + r.height + m > contentY + height)
                contentY = Math.min(Math.max(0, contentHeight - height), r.y + r.height + m - height)
        }

        Item {
            // Inside the view's shadow margin on both sides.
            x: root._shadowPad
            width: contentFlick.width - 2 * root._shadowPad
            height: contentFlick.contentHeight
            opacity: tabSlide.opacity
            transform: tabSlide.shift

            // ── Dashboard ──────────────────────────────────────────────────────────────
            // The numbers on one row, then one card per subject stacked like Settings' (21/10/2026).
            Column {
                id: dashPage
                width: parent.width
                spacing: root._px(16)
                visible: root._tab === "dashboard"
                enabled: root._full
                opacity: root._full ? 1 : 0.4

                readonly property var _streaming: root.dash.streaming || ({})
                readonly property var _audio: root.dash.audio || ({})

                Line {
                    text: qsTr("Read-only · Host management is off for this device in StreamTweak")
                    dim: true
                    visible: root._dashLoaded && !root.hostManagement
                }

                /*
                 * Streaming to another device right now.
                 *
                 * 8.2.0: only ANOTHER device. Whoever is looking at this section is not streaming
                 * from here, so "Streaming to this device" only ever showed the stream just ended —
                 * StreamTweak keeps a session open for 30 s after the disconnect, and the card read
                 * it as a stream (28/10/2026, §98.7). StreamTweak 10.0.6 says `active` only while a
                 * stream is live; from an older host an unnamed device is that same grace period
                 * once the telemetry name has aged out, so it is not shown either (a Moonlight
                 * client, which sends no telemetry, then goes unseen there).
                 */
                readonly property bool _liveFlag: root._versionAtLeast(root.host && root.host.hostVersion
                                                                       ? root.host.hostVersion : "", "10.0.6")
                Rectangle {
                    width: parent.width
                    visible: dashPage._streaming.active === true && !streamingText._me
                             && (streamingText._who.length > 0 || dashPage._liveFlag)
                    height: visible ? streamingText.implicitHeight + root._px(24) : 0
                    radius: root._px(10)
                    color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.12)
                    border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.45)
                    Text {
                        id: streamingText
                        x: root._px(16); width: parent.width - root._px(32)
                        anchors.verticalCenter: parent.verticalCenter
                        wrapMode: Text.WordWrap
                        readonly property string _who: dashPage._streaming.client || ""
                        readonly property bool _me: _who.length > 0 && _who === SystemProperties.clientName()
                        readonly property string _game: dashPage._streaming.game || ""
                        text: (_who.length ? qsTr("Streaming to %1").arg(_who)
                                           : qsTr("Streaming to another device"))
                              + (_game.length ? " · " + _game : "")
                        color: Theme.text
                        font.family: Theme.family
                        font.pixelSize: Theme.pxBody
                    }
                }

                // Network: the link, both directions, and the reason when it cannot change.
                Card {
                    id: netCard
                    title: qsTr("Network")
                    icon: "net"
                    readonly property var _link: { root.host; return root.home ? root.home.linkActionFor(root.hostUuid) : ({ shown: false }) }

                    Pair {
                        label: qsTr("Current link speed")
                        value: root.host && root.host.linkText ? root.host.linkText : "—"
                    }
                    Pair {
                        label: qsTr("Let clients change the link speed")
                        value: netCard._link.allowsLinkControl ? qsTr("On") : qsTr("Off")
                    }
                    ButtonRow {
                        visible: netCard._link.shown === true
                        title: netCard._link.restoring ? qsTr("Restore link speed") : qsTr("Match link speed")
                        hint: netCard._link.reason ? netCard._link.reason.charAt(0).toUpperCase() + netCard._link.reason.slice(1) : ""
                        buttonText: netCard._link.restoring ? qsTr("Restore now") : qsTr("Match")
                        live: netCard._link.disabled !== true
                        onActivated: if (root.home) root.home.runActionFor(root.hostUuid, "linkSpeed")
                    }
                }

                // Spatial audio: on/off from here, device and format on the host.
                Card {
                    title: qsTr("Spatial audio")
                    icon: "headphones"
                    SwitchRow {
                        title: qsTr("Auto-activate on stream")
                        hint: {
                            var a = dashPage._audio
                            var state = !a.device ? ""
                                      : a.available !== true ? qsTr("not available")
                                      : a.active === true    ? qsTr("active")
                                      :                        qsTr("ready")
                            var fmt = (a.format || "").replace(" for Headphones", "")
                            return (fmt.length ? fmt + " · " + state + " · " : "") + qsTr("from the next session")
                        }
                        checked: root._shown("audio", dashPage._audio.enabled === true)
                        // Off is always allowed; On needs the format to exist on the device.
                        live: root.hostManagement && (dashPage._audio.available === true || checked)
                        onToggled: function(value) { root._set("audio", value ? "SETAUDIO ON" : "SETAUDIO OFF", value) }
                    }
                }

                // Windows Update: the state on the left, the dialog a small button away.
                Card {
                    title: qsTr("Windows Update")
                    winMark: true
                    ButtonRow {
                        title: root.upd.pending === true ? qsTr("Restart pending")
                             : root.upd.pending === false ? qsTr("No restart pending")
                             : qsTr("Updates")
                        buttonText: qsTr("Check for updates")
                        onActivated: if (root.home) root.home.runActionFor(root.hostUuid, "updateHost")
                    }
                }
            }

            // ── Apps ───────────────────────────────────────────────────────────────────
            // One row per app, as in Settings, with the app's own icon.
            Column {
                id: appsPage
                width: parent.width
                spacing: root._px(16)
                visible: root._tab === "apps"
                enabled: root._full
                opacity: root._full ? 1 : 0.4

                readonly property var _list: root._devApps || root.apps.apps || []

                Line {
                    text: qsTr("Read-only · Host management is off for this device in StreamTweak")
                    dim: true
                    visible: root._appsLoaded && !root.hostManagement
                }

                Card {
                    title: qsTr("Managed apps")
                    Line {
                        dim: true
                        visible: !root._appsLoaded
                        text: root._full ? qsTr("Asking the host…") : qsTr("No apps to show")
                    }
                    // S45: empty, one line that also says where apps come from.
                    Line {
                        dim: true
                        visible: root._appsLoaded && appsPage._list.length === 0
                        text: qsTr("No managed apps yet · add them in StreamTweak, on the host")
                    }
                    Repeater {
                        model: appsPage._list
                        SwitchRow {
                            readonly property string _key: "app:" + modelData.id
                            iconData: modelData.icon || ""
                            title: modelData.name
                            hint: modelData.found === false ? qsTr("Not found on the host")
                                  : checked ? qsTr("Closed when a stream starts, relaunched when it ends")
                                            : qsTr("Not managed")
                            checked: root._shown(_key, modelData.managed === true)
                            live: root.hostManagement && root._devApps === null
                            onToggled: function(value) {
                                root._set(_key, "SETAPP " + String(modelData.id).toUpperCase()
                                                + (value ? " ON" : " OFF"), value)
                            }
                        }
                    }
                    Line {
                        dim: true
                        visible: appsPage._list.length > 0
                        text: qsTr("Added and removed in StreamTweak, on the host")
                    }
                }
            }

            // ── NVIDIA Sentinel ────────────────────────────────────────────────────────
            Column {
                id: nvPage
                width: parent.width
                spacing: root._px(16)
                visible: root._tab === "nvidia"
                enabled: root._full
                opacity: root._full ? 1 : 0.4

                readonly property var _profile: root.nv.profile || ({})
                property bool _showAll: false
                readonly property var _sentinel: root.nv.sentinel || ({})
                readonly property int _shown: 8

                Line {
                    text: qsTr("Read-only · Host management is off for this device in StreamTweak")
                    dim: true
                    visible: root._nvLoaded && !root.hostManagement
                }

                Card {
                    title: qsTr("GPU and driver")
                    icon: "nvidia_eye"
                    Pair {
                        // The host names its own GPU (StreamTweak 10.0.0); the pairing data is the
                        // fallback, and it is often empty.
                        label: root.nv.gpu ? root.nv.gpu
                             : (root.host && root.host.gpuModel ? root.host.gpuModel : qsTr("NVIDIA GPU"))
                        value: (root.nv.driver || "").replace("NVIDIA ", "")
                               + (root.nv.driver_date ? " · " + root.nv.driver_date : "")
                    }
                }

                // S46: no title — the row says it (as the first card of Network and Overlay).
                Card {
                    SwitchRow {
                        title: qsTr("Auto-restore my profile")
                        hint: nvPage._profile.saved !== true ? qsTr("No profile saved · save one in StreamTweak, on the host")
                              : nvPage._sentinel.last_restore
                                ? qsTr("Last restored %1").arg(nvPage._sentinel.last_restore)
                                : qsTr("Re-applies your saved profile if NVIDIA App resets it")
                        checked: root._shown("sentinel", nvPage._sentinel.enabled === true)
                        // Off is always allowed; On needs a saved profile to put back.
                        live: root.hostManagement && (nvPage._profile.saved === true || checked)
                        onToggled: function(value) { root._set("sentinel", value ? "SETSENTINEL ON" : "SETSENTINEL OFF", value) }
                    }
                    Line {
                        visible: nvPage._sentinel.stuck === true
                        text: qsTr("Auto-restore is not working · the driver refused the profile, save it again in StreamTweak")
                        color: Theme.danger
                    }
                }

                Card {
                    title: qsTr("Captured settings")
                    visible: root._nvLoaded
                    Line {
                        dim: true
                        text: nvPage._profile.saved === true
                              // Plural by hand: no translation is loaded, so %n forms do not apply.
                              ? ((nvPage._profile.count || 0) === 1 ? qsTr("1 setting in your profile")
                                                                    : qsTr("%1 settings in your profile").arg(nvPage._profile.count || 0))
                                + (nvPage._profile.saved_at ? " · " + qsTr("saved %1").arg(nvPage._profile.saved_at) : "")
                              : qsTr("No profile saved · save one in StreamTweak, on the host")
                    }
                    // One under the other: side by side the longer names and values were cut.
                    Repeater {
                        model: {
                            var all = nvPage._profile.settings || []
                            return nvPage._showAll ? all : all.slice(0, nvPage._shown)
                        }
                        Pair { label: modelData.name; value: modelData.value }
                    }
                    ButtonRow {
                        visible: (nvPage._profile.settings || []).length > nvPage._shown
                        title: ""
                        buttonText: nvPage._showAll ? qsTr("Show fewer")
                                                    : qsTr("Show all %1").arg((nvPage._profile.settings || []).length)
                        onActivated: nvPage._showAll = !nvPage._showAll
                    }
                }
            }
            // ── Hue Sync (8.4.0) ───────────────────────────────────────────────────────
            /*
             * Variant B of docs/mockups/huesync (Marcello, 03/11/2026): the bridge's areas as tiles,
             * the one streaming lit with who streams to it, a sentence on what the host does, the
             * rules in one card. The host half is StreamTweak 10.1.0's (HUESYNC / HUEPAIR / SETHUE);
             * taking the lights back is this device's alone — restart its own Hue Sync, which then
             * syncs again — so it stays live on any host. A bridge streams to one area at a time, and
             * a displaced Hue Sync does not resume by itself (measured 03/11/2026).
             */
            Column {
                id: huePage
                width: parent.width
                spacing: root._px(16)
                visible: root._tab === "hue"

                readonly property var _bridge: root.hue.bridge || ({})
                readonly property var _rules: root.hue.rules || ({})
                readonly property var _areas: root.hue.areas || []
                readonly property bool _paired: _bridge.paired === true
                readonly property bool _unreadable: _paired && root._hueLoaded && _bridge.readable === false
                readonly property var _active: {
                    for (var i = 0; i < _areas.length; i++) if (_areas[i].active) return _areas[i]
                    return null
                }
                readonly property string _me: root.computerModel ? root.computerModel.thisDeviceName() : ""
                readonly property bool _mine: _active !== null
                    && String(_active.device || "").toLowerCase() === _me.toLowerCase()
                readonly property bool _hostHas: _active !== null
                    && String(_active.device || "").toLowerCase() === String(root.hue.host_device || "").toLowerCase()
                readonly property bool _hold: root._shown("huehold", _rules.hold === true)
                readonly property string _giveWay: root._shown("huegiveway", _rules.give_way === "this" ? "this" : "any")
                // Who the host gives way to now, as the rule reads: every stream, or this device's.
                // With "this device" the host gives way only to the device the rule names — the name
                // it enrolled with, which is also the computer name Hue Sync writes on the bridge.
                readonly property bool _hostWaits: _hold && _active !== null && !_hostHas
                    && (_giveWay === "any"
                        || String(_active.device || "").toLowerCase() === String(_rules.give_way_device || "").toLowerCase())
                property bool _installed: root.computerModel ? root.computerModel.hueClientInstalled() : false
                property bool _autoBack: root.computerModel && root.hostIndex >= 0 ? root.computerModel.hueAutoTakeBack(root.hostIndex) : false
                property bool _takingBack: false

                function _owner(a) {
                    return (a.app ? a.app : qsTr("An app")) + (a.device ? qsTr(" on %1").arg(a.device) : "")
                }
                function _takeBack() {
                    if (!root.computerModel || _takingBack) return
                    _takingBack = true
                    root.computerModel.hueTakeBack()
                }
                Connections {
                    target: root.computerModel
                    function onHueTakeBackDone(ok) {
                        huePage._takingBack = false
                        if (!ok) root.appShell && root.appShell.notice(qsTr("Hue Sync could not be started on this device"))
                        settleTimer.verb = "HUESYNC"; settleTimer.restart()
                    }
                }

                Line {
                    text: qsTr("Read-only · Host management is off for this device in StreamTweak")
                    dim: true
                    visible: root._hueOk && root._hueLoaded && !root.hostManagement && !root.hue.host_management
                }
                Line {
                    text: qsTr("Hue Sync is not installed on this device")
                    dim: true
                    visible: !huePage._installed
                }

                // ── The bridge ──
                Card {
                    title: huePage._paired ? (huePage._bridge.model || qsTr("Hue bridge")) : qsTr("Hue bridge")
                    enabled: root._hueOk
                    opacity: root._hueOk ? 1 : 0.4

                    ButtonRow {
                        visible: !huePage._paired
                        title: qsTr("Not paired")
                        hint: huePage._bridge.pairing === true ? qsTr("Press the button on the bridge now…")
                            : huePage._bridge.pair_result === "timeout"   ? qsTr("The button was not pressed in time · try again")
                            : huePage._bridge.pair_result === "no_bridge" ? qsTr("No Hue bridge found on %1's network").arg(root.hostName)
                            : huePage._bridge.pair_result === "bad_cert"  ? qsTr("That device did not identify itself as a Hue bridge")
                            : qsTr("Pair, then press the button on the bridge within a minute")
                        buttonText: qsTr("Pair")
                        live: root.hostManagement && huePage._bridge.pairing !== true
                        onActivated: root._set("huepair", "HUEPAIR", true)
                    }

                    // The areas, the one streaming lit — three to a row, fewer as the window narrows.
                    // S47: hidden with no area to show — it left an empty band under the title.
                    Flow {
                        visible: huePage._paired && huePage._areas.length > 0
                        width: parent.width
                        spacing: root._px(14)
                        topPadding: root._px(6)
                        bottomPadding: root._px(6)
                        readonly property int _cols: Math.max(1, Math.min(3, huePage._areas.length, Math.floor(width / root._px(240))))
                        Repeater {
                            model: huePage._areas
                            Rectangle {
                                id: areaTile
                                required property var modelData
                                readonly property bool on: modelData.active === true
                                readonly property bool mineArea: String(modelData.device || "").toLowerCase() === huePage._me.toLowerCase()
                                width: Math.floor((parent.width - (parent._cols - 1) * root._px(14)) / parent._cols)
                                height: tileCol.implicitHeight + root._px(28)
                                radius: root._px(10)
                                color: on ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.light ? 0.16 : 0.10)
                                          : Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.03)
                                // The active area: the selected one's 55 % hairline; no grey line at rest.
                                border.color: Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.55)
                                border.width: on ? 1 : 0
                                Column {
                                    id: tileCol
                                    x: root._px(16); y: root._px(14)
                                    width: parent.width - root._px(32)
                                    spacing: root._px(6)
                                    Text {
                                        width: parent.width
                                        elide: Text.ElideRight
                                        // ⚠️ Plain text: the area's name comes from the Hue bridge,
                                        // through the host — never markup (05/11/2026, security review).
                                        textFormat: Text.PlainText
                                        text: areaTile.modelData.name
                                        color: Theme.text
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxTitle
                                        font.bold: true
                                    }
                                    Text {
                                        text: areaTile.modelData.lights === 1 ? qsTr("1 light")
                                            : areaTile.modelData.lights === 0 ? qsTr("No lights")
                                            : qsTr("%1 lights").arg(areaTile.modelData.lights)
                                        color: Theme.text3
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxSmall
                                    }
                                    Row {
                                        spacing: root._px(8)
                                        width: parent.width
                                        Rectangle {
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: root._px(8); height: width; radius: width / 2
                                            color: !areaTile.on ? Theme.text3 : areaTile.mineArea ? Theme.online : Theme.warning
                                        }
                                        Text {
                                            width: parent.width - root._px(16)
                                            elide: Text.ElideRight
                                            // Plain text: app and device are the bridge's whitelist names.
                                            textFormat: Text.PlainText
                                            text: areaTile.on ? huePage._owner(areaTile.modelData) : qsTr("Not syncing")
                                            color: Theme.text2
                                            font.family: Theme.family
                                            font.pixelSize: Theme.pxSmall
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // What the host will do, in a sentence — and the way to get the lights back.
                    ButtonRow {
                        visible: huePage._paired
                        // StreamTweak 10.5.0: an unreadable bridge says so (no areas would read as «Free»),
                        // and with the rule on the host waits for it rather than starting Hue Sync.
                        title: huePage._unreadable ? qsTr("%1 cannot read the bridge").arg(root.hostName)
                             : huePage._hostHas ? qsTr("Hue Sync is syncing on %1").arg(root.hostName)
                             : huePage._hostWaits ? qsTr("%1 waits · the lights are in use").arg(root.hostName)
                             : huePage._active === null ? qsTr("Free · Hue Sync on %1 can start").arg(root.hostName)
                             : qsTr("%1 takes the lights when Hue Sync starts there").arg(root.hostName)
                        hint: huePage._unreadable ? (huePage._hold ? qsTr("Hue Sync waits there until it answers") : "")
                            : huePage._hostWaits ? qsTr("Hue Sync starts there when they are free") : ""
                        buttonText: huePage._takingBack ? qsTr("Taking back…") : qsTr("Take back")
                        // S47: only while another device has the lights — free ones have nothing to take back.
                        button.visible: huePage._active !== null && !huePage._mine && !huePage._unreadable
                        live: huePage._installed && !huePage._takingBack
                        onActivated: huePage._takeBack()
                    }
                }

                // ── Rules ──
                Card {
                    title: qsTr("Rules")

                    Column {
                        width: parent.width
                        enabled: root._hueOk
                        opacity: root._hueOk ? 1 : 0.4

                        SwitchRow {
                            title: qsTr("Wait while the lights are in use")
                            hint: qsTr("StreamTweak starts Hue Sync on %1 only when no other device is syncing").arg(root.hostName)
                            checked: huePage._hold
                            live: root.hostManagement && huePage._paired
                            onToggled: function(value) { root._set("huehold", value ? "SETHUE HOLD ON" : "SETHUE HOLD OFF", value) }
                        }

                        // Give way to: any device, or only this one.
                        Item {
                            width: parent.width
                            implicitHeight: Math.max(gwTexts.implicitHeight, gwSel.height, root._px(58))
                            height: implicitHeight
                            Column {
                                id: gwTexts
                                anchors.left: parent.left
                                anchors.right: gwSel.left
                                anchors.rightMargin: root._px(16)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: root._px(3)
                                Text {
                                    width: parent.width
                                    text: qsTr("Give way to")
                                    color: Theme.text
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxBody
                                    font.bold: true
                                }
                                Text {
                                    width: parent.width
                                    wrapMode: Text.WordWrap
                                    // Plain text: give_way_device is a device's own name, sent by the host.
                                    textFormat: Text.PlainText
                                    text: huePage._giveWay === "any" ? qsTr("Any device: this one, another PC, a TV")
                                        : huePage._rules.give_way_mine === true || root._pending["huegiveway"] !== undefined
                                          ? qsTr("Only this device · any other is taken over as before")
                                          : qsTr("Only %1, chosen from that device").arg(huePage._rules.give_way_device || qsTr("another device"))
                                    color: Theme.text2
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxSmall
                                }
                            }
                            SegmentedSelector {
                                id: gwSel
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                labels: [qsTr("Any device"), qsTr("This device")]
                                currentIndex: huePage._giveWay === "this" ? 1 : 0
                                enabled: root.hostManagement && huePage._paired && huePage._hold
                                opacity: enabled ? 1.0 : 0.4
                                onActivated: function(index) {
                                    root._set("huegiveway", index === 1 ? "SETHUE GIVEWAY THIS" : "SETHUE GIVEWAY ANY",
                                              index === 1 ? "this" : "any")
                                }
                            }
                        }

                        // Hue Sync's own start with Windows would beat StreamTweak to the lights:
                        // read on the host, never changed from here (Marcello, 03/11/2026).
                        Line {
                            visible: huePage._hold && root.hue.startup_task === true
                            text: qsTr("Hue Sync also starts with Windows on %1 · turn it off there, in Settings › Apps › Startup, or it takes the lights first").arg(root.hostName)
                            color: Theme.warning
                            topPadding: root._px(4)
                            bottomPadding: root._px(12)
                        }
                    }

                    // This device's own half: alive on any host.
                    SwitchRow {
                        // 9.2.1: kept from StreamLight's start to its close (ComputerModel::watchHueLights).
                        title: qsTr("Keep them on this device")
                        hint: root._hueOk ? qsTr("While StreamLight is open: Hue Sync started here, the lights taken back from any other device")
                                          : qsTr("Needs StreamTweak 10.1 on %1, which tells this device who has the lights").arg(root.hostName)
                        checked: huePage._autoBack && root._hueOk
                        live: root._hueOk && huePage._installed
                        onToggled: function(value) {
                            root.computerModel.setHueAutoTakeBack(root.hostIndex, value)
                            huePage._autoBack = value
                        }
                    }
                    ButtonRow {
                        visible: !root._hueOk
                        title: qsTr("Take the lights back")
                        hint: qsTr("Restarts Hue Sync on this device")
                        buttonText: huePage._takingBack ? qsTr("Taking back…") : qsTr("Take back")
                        live: huePage._installed && !huePage._takingBack
                        onActivated: huePage._takeBack()
                    }
                }
            }
            // ── Setup ──────────────────────────────────────────────────────────────────
            // What used to be the StreamTweak tab of Settings (moved 21/10/2026): the integration's
            // switch for THIS host, the two choices of this device that go with it, what StreamTweak
            // adds, and where to get it. Always here — and alone when the host cannot give the other
            // tabs anything (switched off, not found, too old, pending, denied, offline).
            Column {
                id: setupPage
                width: parent.width
                spacing: root._px(16)
                visible: root._tab === "setup"

                // A CAPS while this tab is up, as Settings did: the one question — does this host
                // run StreamTweak — asked even with the integration switched off, which is exactly
                // when it matters. Also brings the host's clipboard sharing ("on", "off", "" before
                // 8.7.0).
                property string presence: ""      // "" checking · found · missing
                property string clip: ""
                property string mic: ""           // its microphone sharing: on · off · setup · "" before 10.8.0
                // This device's microphones, read when the page opens and when one is chosen.
                property var mics: []
                function probe() {
                    if (root.computerModel && root.hostIndex >= 0)
                        root.computerModel.probeStreamTweakPresence(root.hostIndex)
                }
                onVisibleChanged: if (visible) { probe(); mics = SystemProperties.microphones() }
                // As soon as the host's row is known, too: the line on top of a greyed tab says
                // the same thing as this page, and would say "Checking…" for ten seconds.
                readonly property int _idx: root.hostIndex
                on_IdxChanged: probe()
                // Also while the other tabs are greyed.
                Timer {
                    interval: 10000; repeat: true; triggeredOnStart: true
                    running: setupPage.visible || !root._full
                    onTriggered: setupPage.probe()
                }
                Connections {
                    target: root.computerModel
                    function onStreamTweakPresenceReceived(idx, found, clip, mic) {
                        if (idx !== root.hostIndex || root._devSetup !== "") return
                        setupPage.presence = found ? "found" : "missing"
                        setupPage.clip = clip
                        setupPage.mic = mic
                    }
                }

                readonly property bool _on: root.host ? root.host.stEnabled !== false : false
                readonly property string _pin:
                    (root.home && root.home.stPinHostUuid === root.hostUuid) ? root.home.stPinValue : ""
                readonly property string _version: root._devSetup === "behind" ? "10.3.0"
                                                 : root.host && root.host.hostVersion ? root.host.hostVersion : ""
                // S48 (08/12/2026, Marcello: «solo quando serve»): what StreamTweak adds and where to get
                // it are shown only when the host needs it — not found, switched off here, or too old for
                // this section — and the release line only when the host is behind it.
                readonly property string _latest: AppUpdate.latestStreamTweak.replace(/^v/i, "")
                function _older(a, b) {
                    var x = a.split("."), y = b.split(".")
                    for (var i = 0; i < Math.max(x.length, y.length); i++) {
                        var p = parseInt(x[i] || "0"), q = parseInt(y[i] || "0")
                        if (p !== q) return p < q
                    }
                    return false
                }
                readonly property bool _missing: presence === "missing"
                readonly property bool _tooOld: root._auth === "authorized" && !!root.host && root.host.hostSection !== true
                readonly property bool _behind: _version.length > 0 && _latest.length > 0 && _older(_version, _latest)
                readonly property bool _pitch: _missing || (presence === "found" && !_on) || _tooOld

                // One line on where things stand with this host.
                readonly property string _status: {
                    if (!root._online)                return qsTr("Offline · can't check right now")
                    // 9.5.1: no answer is all that is known — not installed, closed, or a firewall.
                    if (presence === "missing")       return _on ? qsTr("Not reachable on this host")
                                                                 : qsTr("Not reachable on this host · off on this device")
                    if (presence === "")              return qsTr("Checking…")
                    if (!_on)                         return qsTr("Found on this host · off on this device")
                    if (root._auth === "pending")     return qsTr("Waiting for approval on the host")
                    if (root._auth === "denied")      return qsTr("Access denied on the host")
                    if (root._auth === "authorized" && root.host && root.host.hostSection !== true)
                        return _version.length ? qsTr("StreamTweak %1 · update it to 10.0 for the other tabs").arg(_version)
                                               : qsTr("Update StreamTweak to 10.0 for the other tabs")
                    if (root._auth === "authorized")  return _version.length ? qsTr("Connected · StreamTweak %1").arg(_version)
                                                                             : qsTr("Connected")
                    return qsTr("Connecting…")
                }

                Card {
                    title: qsTr("StreamTweak on %1").arg(root.hostName)
                    SwitchRow {
                        title: qsTr("Use StreamTweak with this host")
                        hint: setupPage._status
                        checked: setupPage._on
                        // Never greyed, not even offline: the user's decision about a host.
                        onToggled: function(v) {
                            if (root.computerModel && root.hostIndex >= 0)
                                root.computerModel.setStreamTweakEnabled(root.hostIndex, v)
                        }
                    }
                    Line {
                        dim: true
                        visible: root._online && setupPage._missing
                        text: qsTr("Make sure StreamTweak is installed and running on this host, and that Windows Firewall allows incoming connections")
                    }
                    // Pending: the PIN the host is showing, to compare.
                    Row {
                        visible: setupPage._on && root._auth === "pending" && setupPage._pin.length > 0
                        spacing: root._px(10)
                        Repeater {
                            model: setupPage._pin.split("")
                            Rectangle {
                                width: root._px(40); height: root._px(48)
                                radius: root._px(8)
                                // A wash, no grey line (25/11/2026).
                                color: Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.08)
                                Text {
                                    anchors.centerIn: parent
                                    text: modelData
                                    color: Theme.inkText
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxH2
                                    font.bold: true
                                }
                            }
                        }
                    }
                    Line {
                        dim: true
                        visible: setupPage._on && root._auth === "pending"
                        text: qsTr("Approve the request with this PIN in StreamTweak, on the host · streaming is never affected")
                    }
                    ButtonRow {
                        visible: setupPage._on && root._auth === "denied"
                        title: qsTr("Ask again")
                        hint: qsTr("You can still stream · the host's management waits for the approval")
                        buttonText: qsTr("Request access")
                        onActivated: if (root.home) root.home.runActionFor(root.hostUuid, "requestStAuth")
                    }
                }

                // This device's choices: they apply to every host, and are set here, beside the one
                // they depend on.
                Card {
                    title: qsTr("This device")
                    SwitchRow {
                        // Why the clipboard will not be shared with this host though it is on here.
                        readonly property string _issue:
                            !StreamingPreferences.clipboardSync || !setupPage._on
                                || setupPage.presence !== "found" ? ""
                            : setupPage.clip === "off" ? qsTr(" · off on this host")
                            : setupPage.clip === ""    ? qsTr(" · needs StreamTweak 8.7.0 on this host")
                            : ""
                        title: qsTr("Share clipboard")
                        hint: qsTr("Text, up to 32 KB · every host") + _issue
                        checked: StreamingPreferences.clipboardSync
                        onToggled: function(v) {
                            StreamingPreferences.clipboardSync = v
                            // Persisted on the toggle: an app killed rather than closed never saves.
                            StreamingPreferences.save()
                        }
                    }
                    // 9.5.0 (issue #68), as docs/mockups/microfono.
                    SwitchRow {
                        readonly property string _issue:
                            !StreamingPreferences.shareMicrophone || !setupPage._on
                                || setupPage.presence !== "found" ? ""
                            : setupPage.mic === "off"   ? qsTr(" · off on this host")
                            : setupPage.mic === "setup" ? qsTr(" · set it up in StreamTweak on this host")
                            : setupPage.mic === ""      ? qsTr(" · needs StreamTweak 10.8.0 on this host")
                            : ""
                        title: qsTr("Share microphone")
                        since: "9.5.0"
                        hint: qsTr("Talk in the host's games and voice apps · every host") + _issue
                        checked: StreamingPreferences.shareMicrophone
                        onToggled: function(v) {
                            StreamingPreferences.shareMicrophone = v
                            StreamingPreferences.save()
                        }
                    }
                    ButtonRow {
                        id: micRow
                        readonly property string _chosen: {
                            var id = StreamingPreferences.microphone
                            if (id === "") return qsTr("Default device")
                            for (var i = 0; i < setupPage.mics.length; i++)
                                if (setupPage.mics[i].id === id) return setupPage.mics[i].name
                            return ""      // unplugged: the default one is used until it is back
                        }
                        title: qsTr("Microphone")
                        hint: setupPage.mics.length === 0 ? qsTr("None found on this device")
                            : _chosen === "" ? qsTr("The one chosen is not connected · the default one is used")
                            : qsTr("With headphones, the game does not get back into it")
                        buttonText: _chosen === "" ? qsTr("Default device")
                                  : _chosen.length > 34 ? _chosen.slice(0, 33) + "…" : _chosen
                        prompt: qsTr("Choose")
                        onActivated: {
                            setupPage.mics = SystemProperties.microphones()
                            var id = StreamingPreferences.microphone
                            var l = [ { kind: "", label: qsTr("Default device"), glyph: id === "" ? "\uE73E" : "" } ]
                            for (var i = 0; i < setupPage.mics.length; i++)
                                l.push({ kind: setupPage.mics[i].id, label: setupPage.mics[i].name,
                                         glyph: id === setupPage.mics[i].id ? "\uE73E" : "" })
                            micMenu.items = l
                            micMenu._lastKind = id
                            micMenu.anchorItem = button
                            micMenu.open()
                        }
                    }
                    SwitchRow {
                        // The host's active profile can decide this one; then it is shown, not changed.
                        readonly property bool _locked: !!(root.host && root.host.streamOverride
                                                          && root.host.streamOverride.waitgame !== undefined)
                        title: qsTr("Wait for the game to appear")
                        hint: _locked
                              ? qsTr("Set by the host profile “%1”").arg(root.host.activeProfileName || "")
                              : qsTr("Keep the launch screen up until the game is on screen · every host")
                        checked: _locked ? root.host.streamOverride.waitgame === true
                                         : StreamingPreferences.waitForGameOnScreen
                        live: !_locked && setupPage._on
                        onToggled: function(v) {
                            StreamingPreferences.waitForGameOnScreen = v
                            StreamingPreferences.save()
                        }
                    }
                }

                // What switching StreamTweak on gives this device, as Settings listed it — only while
                // the host does not give it yet (S48).
                Card {
                    visible: setupPage._pitch
                    title: qsTr("Features")
                    GridLayout {
                        width: parent.width
                        columns: root._designW >= 900 ? 3 : 1
                        uniformCellWidths: true
                        columnSpacing: root._px(24)
                        rowSpacing: root._px(6)
                        Repeater {
                            model: [
                                // The same things, and nothing else, as the page about the other app in
                                // both setups (StreamLight.iss, StreamTweak's Installer.iss).
                                [ qsTr("Network and launch"),
                                  qsTr("Host link speed matched to this device"),
                                  qsTr("Speed restored when you say so, back on Home"),
                                  qsTr("The host's Tailscale address, found by itself"),
                                  qsTr("Wait until the game is on screen"),
                                  qsTr("A game left open after Quit, flagged") ],
                                [ qsTr("Remote"),
                                  qsTr("Sleep, restart or shut down the host"),
                                  qsTr("Windows Update · check, install, restart"),
                                  qsTr("Unlock with your PIN after waking it"),
                                  qsTr("Copy on one side, paste on the other"),
                                  qsTr("This device's microphone in the host's games"),
                                  qsTr("Windows' touch keyboard, from the controller") ],
                                [ qsTr("On screen"),
                                  qsTr("Host GPU, CPU and network in the overlay"),
                                  qsTr("Dashboard, sessions, library, apps, Sentinel here"),
                                  qsTr("Every session graded, here and on the host"),
                                  qsTr("Game wallpapers, logos and store marks"),
                                  qsTr("Hue Sync that leaves the lights to this device") ]
                            ]
                            Column {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                spacing: root._px(4)
                                Text {
                                    text: modelData[0]
                                    color: Theme.text3
                                    font.family: Theme.family
                                    font.pixelSize: Theme.pxCaption
                                    font.bold: true     // S48: in sentence case, a level under the card's title
                                }
                                Repeater {
                                    model: modelData.slice(1)
                                    Text {
                                        width: parent.width
                                        wrapMode: Text.WordWrap
                                        text: "▸  " + modelData
                                        color: Theme.text
                                        font.family: Theme.family
                                        font.pixelSize: Theme.pxSmall
                                    }
                                }
                            }
                        }
                    }
                }

                // Where to get it: StreamTweak missing, too old for the section, or behind the latest
                // release — compared with the host's own version (S48).
                Card {
                    visible: setupPage._missing || setupPage._tooOld || setupPage._behind
                    title: qsTr("StreamTweak")
                    ButtonRow {
                        title: setupPage._missing
                               ? qsTr("Install it on %1").arg(root.hostName)
                               : setupPage._latest.length > 0
                                 ? qsTr("StreamTweak %1 is out").arg(setupPage._latest)
                                 : qsTr("Update it on %1").arg(root.hostName)
                        hint: setupPage._missing ? qsTr("by FoggyBytes · it gives this section its tabs")
                              : setupPage._version.length > 0 ? qsTr("%1 has %2").arg(root.hostName).arg(setupPage._version)
                              : ""
                        buttonText: qsTr("GitHub releases")
                        onActivated: Qt.openUrlExternally("https://github.com/FoggyBytes/StreamTweak/releases")
                    }
                    Line {
                        dim: true
                        visible: root._online && setupPage._missing
                        text: qsTr("Already installed? Look at Status in StreamTweak, or run its installer again to configure Windows Firewall")
                    }
                }
            }
        }
    }
    EdgeFade { view: contentFlick }

    // This device's microphones (Setup): the menu of Options, beside the button that opened it.
    HostOptionsDialog {
        id: micMenu
        appShell: root.appShell
        width: Math.round(620 * Theme.k)
        onChosen: function(kind) {
            StreamingPreferences.microphone = kind
            StreamingPreferences.save()
            close()
        }
        onClosed: {
            if (root._tab === "setup") root._returnTo = micRow.button
            Qt.callLater(root.focusFirst)
        }
    }
}
