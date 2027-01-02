import QtQuick

/*
 * "Shall I put the host's link back?" — when that is asked, and when it no longer has to be. The
 * logic alone, out of HomeScreen.qml in 9.5.0 so that it can be tested (tests/linkask); Home draws
 * the question and wires the rest. Nothing here is visible.
 *
 * A stream that ends arms it (arm), with the host by uuid. It is then asked on the way from the host
 * page to Home (askNow), or a moment after a stream launched from Home (askSoon). Before anything is
 * put on screen the host says what state it is in (NETINFO):
 *   · nothing switched: there is no question;
 *   · switched: the question, once — if Home is there to show it. Otherwise it waits for Home, and
 *     the host is asked again then;
 *   · still streaming: it goes on saying so for a moment after the end, so it is asked again a few
 *     times, and after those the session counts as paused and resumable: no question;
 *   · no answer, which is NOT "nothing switched": asked again a few times, and then left for the next
 *     time one comes back from that host's page.
 *
 * ⚠️ `blocking` holds the self-update's Install now (HomeScreen, installBlocked): quitting past the
 * question would leave the host at the streaming speed. So it must always end: every path above
 * does, in a handful of attempts once Home is there.
 */
Item {
    id: ask

    /// ComputerModel. requestHostNetInfo() says whether anything was sent at all: with the host held
    /// asleep nothing is, and no answer will come.
    property var  model: null
    /// The row of hostUuid now, -1 when the host is gone.
    property int  hostIndex: -1
    /// Home is on screen with nothing over it, and no link is being put back already.
    property bool homeFree: false

    property string hostUuid: ""
    property string hostName: ""
    property bool   probing: false
    readonly property bool blocking: hostUuid !== "" && hostIndex >= 0 && !_gaveUp

    signal question(string uuid, string hostName)

    property int  retryMs: 2500
    property int  replyMs: 4000         // StreamTweakBridge answers or gives up within 3 s
    readonly property int maxTries: 4
    property int  _tries: 0
    property bool _gaveUp: false

    // Without the integration on that host there is nothing to ask, and nothing that could answer.
    function arm(idx, uuid, name) {
        if (idx < 0 || uuid === "") return
        if (!model.streamTweakEnabled(idx)) {
            if (uuid === hostUuid) clear()
            return
        }
        clear()
        hostUuid = uuid
        hostName = name
    }

    function clear() {
        soonTimer.stop()
        replyTimer.stop()
        probing  = false
        hostUuid = ""
        hostName = ""
        _tries   = 0
        _gaveUp  = false
    }

    function askSoon() {
        if (hostUuid === "" || probing) return
        _tries  = 0
        _gaveUp = false
        soonTimer.restart()
    }

    function askNow() {
        if (hostUuid === "" || probing) return
        _tries  = 0
        _gaveUp = false
        _ask()
    }

    function _ask() {
        soonTimer.stop()
        if (hostIndex < 0 || !model.streamTweakEnabled(hostIndex)) { clear(); return }
        _tries++
        if (!model.requestHostNetInfo(hostIndex)) { _noAnswer(); return }
        probing = true
        replyTimer.restart()
    }

    function _noAnswer() {
        probing = false
        if (_tries < maxTries) soonTimer.restart()
        else                   _gaveUp = true
    }

    /// A NETINFO reply about hostIndex; an empty map when the host did not answer. False when it was
    /// not waited for.
    function answered(info) {
        if (!probing) return false
        replyTimer.stop()
        if (info.switched === undefined) { _noAnswer(); return true }
        probing = false
        if (info.sessionActive === true && _tries < maxTries) { soonTimer.restart(); return true }
        if (info.switched !== true || info.sessionActive === true) { clear(); return true }
        if (!homeFree) { _tries = 0; soonTimer.restart(); return true }

        var uuid = hostUuid, name = hostName
        clear()
        question(uuid, name)
        return true
    }

    Timer {
        id: soonTimer
        interval: ask.retryMs
        // Not over another page, a menu, a question or the next stream: as soon as Home is back.
        onTriggered: if (ask.homeFree || ask.hostIndex < 0) ask._ask(); else restart()
    }

    Timer {
        id: replyTimer
        interval: ask.replyMs
        onTriggered: ask._noAnswer()
    }
}
