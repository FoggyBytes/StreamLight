import QtQuick

/*
 * ── A scene of the Guide (Settings → Guide) ─────────────────────────────────────────────────────
 *
 * What every animated lesson has in common. A scene is drawn 1080 units high and at least 1920 wide —
 * wider on the Guide page, where it fills the place it is given — and scaled by GuidePlayer, and everything in it is a FUNCTION OF `t`, the milliseconds into its loop: no
 * animation objects of its own. That is what lets the dialog pause it, jump to a step, and show a
 * still per step under Reduce animations — with one clock, GuidePlayer's.
 *
 * Three steps, matching the lesson's three cards under the picture. A scene sets:
 *   loop    how long it lasts, ms
 *   cuts    where step 2 and step 3 begin
 *   starts  where the D-pad lands on each step
 *   stills  the moment that shows each step best (paused, or with animations reduced)
 * and overrides pressed() when its steps have buttons.
 *
 * ⚠️ Invented games only: a scene is shipped inside the app.
 */
Item {
    id: scene
    width: 1920
    height: 1080
    clip: true

    property real t: 0
    property real loop: 13500
    property var  cuts:   [4500, 9000]
    property var  starts: [0, 4500, 9000]
    property var  stills: [2500, 7000, 11500]
    // Under Reduce animations the loop does not run, so it does not fade at its ends either.
    property bool still: false
    // Its first time round: it comes in under the scene before it, not out of the dark (GuidePlayer).
    property bool opening: true

    readonly property int  step: t < cuts[0] ? 0 : t < cuts[1] ? 1 : 2
    readonly property real progress: step === 0 ? t / cuts[0]
                                   : step === 1 ? (t - cuts[0]) / (cuts[1] - cuts[0])
                                   :              (t - cuts[1]) / (loop - cuts[1])

    // How many buttons each step has (GuidePlayer hands them over): a shortcut is drawn with the
    // buttons Settings → Shortcuts gives it now, two or five of them.
    property var keyCounts: [0, 0, 0]
    // A shortcut held from `start`: its buttons go down one after the other, then up together.
    function chord(s, i, start) { return t > start + i * 750 / Math.max(1, keyCounts[s]) && t < start + 1500 }
    // When its last button is down, which is when the app acts.
    function chordDown(s, start) { return start + 60 + Math.max(0, keyCounts[s] - 1) * 750 / Math.max(1, keyCounts[s]) }
    // Where the right stick leans, -1 to 1: its glyph under the picture follows it.
    property real stickX: 0
    property real stickY: 0
    // Is button `i` of step `s` held down at this moment?
    function pressed(s, i) { return false }

    function on(x, y) { return t >= x && t < y }
    // Pressed for a fifth of a second at each of these moments.
    function taps(list) { for (var i = 0; i < list.length; i++) if (on(list[i] - 100, list[i] + 160)) return true; return false }
    // How many of these moments are past.
    function count(list) { var n = 0; for (var i = 0; i < list.length; i++) if (t >= list[i]) n++; return n }
    function mix(a, b, p) { return a + (b - a) * p }
    function linear(x, y) { return Math.max(0, Math.min(1, (t - x) / (y - x))) }
    function ramp(x, y) { return 1 - Math.pow(1 - linear(x, y), 3) }      // OutCubic

    // Which of two screens is in front (GuideDuo): `from`, then at each [moment, side] over to that side.
    function swap(from, moves) {
        var v = from
        for (var i = 0; i < moves.length; i++) {
            var p = linear(moves[i][0], moves[i][0] + 450)
            v = mix(v, moves[i][1], p * p * (3 - 2 * p))
        }
        return v
    }

    // The loop's seam.
    Rectangle {
        anchors.fill: parent
        z: 100
        color: "#0a0e12"
        visible: opacity > 0
        opacity: scene.still ? 0 : Math.max(scene.opening ? 0 : 1 - scene.ramp(0, 350), scene.ramp(scene.loop - 350, scene.loop))
    }
}
