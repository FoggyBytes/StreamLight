import QtQuick
import QtTest

// Home's decisions without Home (9.5.0): the question about the host's link (LinkAsk.qml, the real
// component) and Stop on the game in progress (HomeScreen.qml's own functions, read from the source
// and run against a host made up here). README.md
Item {
    id: root

    // ── The host ────────────────────────────────────────────────────────────
    QtObject {
        id: host
        property bool enabled: true         // StreamTweak integration
        property bool reachable: true       // false: held asleep, or no address
        property int  sent: 0
        function streamTweakEnabled(i) { return i >= 0 && enabled }
        function requestHostNetInfo(i) {
            if (!enabled || !reachable) return false
            sent++
            return true
        }
    }

    property var asked: []

    Loader { id: loader }

    TestCase {
        name: "LinkAsk"
        property var ask: null

        function init() {
            host.enabled = true; host.reachable = true; host.sent = 0
            root.asked = []
            loader.setSource("../../app/gui/LinkAsk.qml", { model: host, hostIndex: 0, homeFree: true, retryMs: 20, replyMs: 60 })
            compare(loader.status, Loader.Ready)
            ask = loader.item
            ask.question.connect(function(uuid, name) { root.asked.push(uuid + "/" + name) })
        }
        function cleanup() { loader.source = "" }

        function reply(info) { tryCompare(ask, "probing", true); verify(ask.answered(info)) }
        readonly property var switched: ({ switched: true, sessionActive: false })

        function test_switched() {
            ask.arm(0, "u1", "FOGGY")
            verify(ask.blocking)
            ask.askSoon()
            reply(switched)
            compare(root.asked, ["u1/FOGGY"])
            verify(!ask.blocking)
            verify(!ask.answered(switched))
            compare(root.asked.length, 1)
        }
        function test_nothingSwitched() {
            ask.arm(0, "u1", "FOGGY")
            ask.askNow()
            reply({ switched: false, sessionActive: false })
            compare(root.asked.length, 0)
            compare(ask.hostUuid, "")
            verify(!ask.blocking)
        }
        function test_integrationOff() {
            host.enabled = false
            ask.arm(0, "u1", "FOGGY")
            verify(!ask.blocking)
            ask.askSoon()
            wait(60)
            compare(host.sent, 0)
            // Turned off between the stream and the question.
            host.enabled = true
            ask.arm(0, "u1", "FOGGY")
            host.enabled = false
            ask.askSoon()
            tryCompare(ask, "blocking", false)
            compare(host.sent, 0)
        }
        function test_heldAsleep() {
            host.reachable = false
            ask.arm(0, "u1", "FOGGY")
            ask.askSoon()
            verify(ask.blocking)
            tryCompare(ask, "blocking", false, 1000)
            compare(host.sent, 0)
        }
        function test_noSignal() {
            ask.arm(0, "u1", "FOGGY")
            ask.askSoon()
            tryCompare(ask, "blocking", false, 2000)
            compare(host.sent, 4)
            wait(100)
            compare(host.sent, 4)
            // Kept, without holding anything, for the next time one comes back from the host's page.
            compare(ask.hostUuid, "u1")
            ask.askNow()
            reply(switched)
            compare(root.asked, ["u1/FOGGY"])
        }
        function test_emptyThenSwitched() {
            ask.arm(0, "u1", "FOGGY")
            ask.askSoon()
            reply({})
            verify(ask.blocking)
            compare(root.asked.length, 0)
            reply(switched)
            compare(root.asked, ["u1/FOGGY"])
        }
        function test_emptyEveryTime() {
            ask.arm(0, "u1", "FOGGY")
            ask.askNow()
            for (var i = 0; i < 4; i++) reply({})
            verify(!ask.blocking)
            compare(root.asked.length, 0)
        }
        function test_stillStreamingForAMoment() {
            ask.arm(0, "u1", "FOGGY")
            ask.askSoon()
            reply({ switched: true, sessionActive: true })
            reply({ switched: true, sessionActive: true })
            reply(switched)
            compare(root.asked, ["u1/FOGGY"])
        }
        function test_stillStreaming() {
            ask.arm(0, "u1", "FOGGY")
            ask.askSoon()
            for (var i = 0; i < 4; i++) reply({ switched: true, sessionActive: true })
            compare(root.asked.length, 0)
            compare(ask.hostUuid, "")
            verify(!ask.blocking)
        }
        function test_inSettings() {
            ask.arm(0, "u1", "FOGGY")
            ask.askSoon()
            tryCompare(ask, "probing", true)
            ask.homeFree = false                    // gone to Settings with the answer on its way
            verify(ask.answered(switched))
            compare(root.asked.length, 0)
            verify(ask.blocking)
            var sent = host.sent
            wait(120)
            compare(host.sent, sent)                // the host is left alone meanwhile
            ask.homeFree = true
            reply(switched)
            compare(root.asked, ["u1/FOGGY"])
        }
        function test_hostRemoved() {
            ask.arm(0, "u1", "FOGGY")
            ask.askSoon()
            tryCompare(ask, "probing", true)
            ask.hostIndex = -1
            verify(!ask.blocking)
            tryCompare(ask, "hostUuid", "", 1000)
            compare(root.asked.length, 0)
            ask.arm(-1, "", "")
            verify(!ask.blocking)
        }
        function test_lateAnswer() {
            ask.arm(0, "u1", "FOGGY")
            verify(!ask.answered(switched))         // nobody asked yet
            compare(root.asked.length, 0)
            verify(ask.blocking)
        }
    }

    // ── Stop on the game in progress ────────────────────────────────────────
    TestCase {
        name: "StopRunning"
        property string source: ""
        property var running: ({})
        property int quits: 0
        property int row: 0

        function initTestCase() {
            var x = new XMLHttpRequest()
            x.open("GET", Qt.resolvedUrl("../../app/gui/HomeScreen.qml"), false)
            x.send()
            source = x.responseText.replace(/\r\n/g, "\n")
            verify(source.length > 0, "set QML_XHR_ALLOW_FILE_READ=1")
        }
        function init() { quits = 0; row = 0 }

        // The function as it is in HomeScreen.qml, up to the brace that closes it.
        function body(name) {
            var from = source.indexOf("    function " + name + "(")
            verify(from >= 0)
            return source.substring(from, source.indexOf("\n    }\n", from) + 6)
        }
        function stop(uuid, name, id) {
            var f = new Function("hostIndexOf", "computerModel", "Qt", "Component", "unlockAppModel", "ComputerManager", "stackView", "homeScreen",
                                 body("_stopRunning") + "\n return _stopRunning")(
                function(u) { return u === "u1" ? row : -1 },
                { runningAppFor: function(i) { return running } },
                { createComponent: function(f) { return { status: 1, createObject: function(p, o) { return o } } } },
                { Ready: 1 },
                { initialize: function() {}, quitRunningApp: function() { quits++ } },
                null,
                { push: function(o) { o.quitRunningAppFn() } },
                null)
            f(uuid, "FOGGY", name, id, "")
        }

        function test_theSameGame()    { running = { name: "Doom", id: 7 }; stop("u1", "Doom", 7);  compare(quits, 1) }
        function test_sameNameOtherId() { running = { name: "Doom", id: 8 }; stop("u1", "Doom", 7);  compare(quits, 0) }
        function test_nothingRunning() { running = {};                      stop("u1", "Doom", 7);  compare(quits, 0) }
        function test_noIdAsked()      { running = {};                      stop("u1", "Doom", 0);  compare(quits, 0) }
        function test_hostGone()       { running = { name: "Doom", id: 7 }; stop("gone", "Doom", 7); compare(quits, 0) }
        function test_theDialogCarriesTheId() {
            var dialog = { opened: 0, open: function() { this.opened++ } }
            new Function("currentHost", "canStopRunning", "_launchBlocked", "_runningFor", "hostUuidAt", "stopRunningDialog",
                         body("askStopRunning") + "\n return askStopRunning")(
                { index: 0, name: "FOGGY" }, true, function() { return false },
                function() { return { name: "Doom", id: 7, cover: "" } }, function() { return "u1" }, dialog)()
            compare(dialog.opened, 1)
            compare(dialog.appId, 7)
            compare(dialog.pcUuid, "u1")
        }
    }
}
