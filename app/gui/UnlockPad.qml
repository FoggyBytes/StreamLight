// 2.15, not the 2.0 the neighbouring files declare: activeFocusOnTab on a plain Item arrived
// in 2.1, and under 2.0 the whole type fails to load rather than just that line.
import Theme 1.0
import QtQuick 2.15
import QtQuick.Controls 2.5

import SdlGamepadKeyNavigation 1.0
import StreamingPreferences 1.0

/*
 * The PIN pad shown while a hidden session sits on the host's logon screen.
 *
 * Digits are buffered in Session (a byte buffer that gets wiped), never here: QML is told
 * the count and nothing else, so the PIN is not sitting in a QString we can neither pin
 * down nor overwrite. This shows dots for that count and emits what the user asked for.
 *
 * Text is kept to the label of the thing being acted on. What each button does is written
 * on the button, so no line explains it.
 *
 * 9.0.0 (plan phase 7, variant A of docs/mockups/vetro/TendeVetroMockup.qml, 23/11/2026): the
 * clock large at the top, in light words with a shadow (§9.6 rule 2), and the pad in a slab of
 * glass below it. The background is StreamSegue's — the host's own picture blurred, or Nebbia —
 * and `onPicture` says which: the slab is dark glass on a picture, the theme's glass on Nebbia
 * (§9.6 rule 1). The keys are flat: a wash, no border at rest, the accent's tint and 2 px for
 * the focus.
 */
Item {
    id: root

    // Digits entered so far, pushed in by the owner from Session::unlockPinLength().
    property int  pinLength : 0
    // The key under the cursor, for the verb printed next to A.
    property int  _focusedKey: 0
    property int  attempt    : 0
    property int  maxAttempts: 3
    property string hostName : ""
    // The background is a picture (dark glass), or Nebbia (the theme's glass).
    property bool onPicture : false

    // Clock and date, laid out like the screen this stands in for, because that is the one
    // thing that says at a glance "this is Windows asking, not StreamLight". It is this
    // device's time, not the host's — the two agree in every case worth drawing.
    property var _now : new Date()
    Timer {
        interval: 1000
        running: root.visible
        repeat: true
        onTriggered: root._now = new Date()
    }

    // "entry" | "checking" | "wrong" | "mute" | "blocked"
    property string state_ : "entry"
    // 9.2.1: opened without StreamTweak, whose start after the sign-in is the only answer —
    // so "mute" there is not the host going quiet but StreamTweak not up yet.
    property bool withoutStreamTweak : false

    readonly property bool _busy : state_ === "checking" || state_ === "blocked"

    signal digitPressed(int digit)
    signal backspacePressed()
    signal submitPressed()
    signal cancelPressed()

    focus: true

    // Sized off the window height, like the launch curtain, so one layout holds from a
    // handheld to a TV. 1 unit = one pixel of the 1080p mockup.
    readonly property real _h : height > 0 ? height : 1080
    readonly property real _u : _h / 1080
    function _px(n) { return Math.round(n * _u) }

    // The words on the slab: light on dark glass, the theme's on the theme's glass.
    readonly property bool _darkGlass: onPicture || !Theme.light
    readonly property color _text:  _darkGlass ? Theme.stageText  : Theme.text
    readonly property color _text2: _darkGlass ? Theme.stageText2 : Theme.text2
    readonly property color _wash:  _darkGlass ? Theme.stageText  : Theme.tintBase
    readonly property color _accent: _darkGlass ? Theme.darkAccent : Theme.inkText

    function _press(index) {
        if (_busy) return
        if (index === 9)  { backspacePressed(); return }
        if (index === 10) { digitPressed(0);    return }
        if (index === 11) { submitPressed();    return }
        digitPressed(index + 1)
    }

    Keys.onEscapePressed: cancelPressed()
    Keys.onReturnPressed: if (!_busy) submitPressed()
    Keys.onEnterPressed:  if (!_busy) submitPressed()
    Keys.onBackPressed:   if (!_busy) backspacePressed()
    Keys.onPressed: function (event) {
        if (_busy) return
        if (event.key >= Qt.Key_0 && event.key <= Qt.Key_9) {
            digitPressed(event.key - Qt.Key_0)
            event.accepted = true
        }
        else if (event.key === Qt.Key_Backspace) {
            backspacePressed()
            event.accepted = true
        }
    }

    // ── Time and date, at the top ────────────────────────────────────────────
    // In the proportions Windows uses: this is the host's logon screen, and saying so with its
    // own shape works better than a sentence explaining it.
    Column {
        id: clock
        anchors.horizontalCenter: parent.horizontalCenter
        y: root._px(70)
        StageText {
            anchors.horizontalCenter: parent.horizontalCenter
            // Follows the same setting as the Home clock: how you read a clock is one preference,
            // not one per screen. The date below does not — this pad is imitating the Windows
            // logon screen, which writes it out in full, and that is what makes it look like
            // Windows asking rather than us.
            text: Qt.formatTime(root._now,
                                StreamingPreferences.clockFormat === StreamingPreferences.CF_12H
                                ? "h:mm AP" : "HH:mm")
            font.pixelSize: root._px(96 * Theme.fontScale)
            font.weight: Font.Medium
            // On the pale Nebbia of Light: the theme's dark words, no shadow (25/11/2026).
            color: root._darkGlass ? Theme.stageText : Theme.text
            shadow: root._darkGlass
        }
        StageText {
            anchors.horizontalCenter: parent.horizontalCenter
            // Explicit locale: Qt.formatDate would use the system's, and this app is
            // English-only by design — an Italian weekday next to "Sign in" reads as a bug.
            text: root._now.toLocaleDateString(Qt.locale("en_GB"), "dddd d MMMM")
            font.pixelSize: root._px(22 * Theme.fontScale)
            color: root._darkGlass ? Theme.stageText2 : Theme.text2
            shadow: root._darkGlass
        }
    }

    // ── The slab ──────────────────────────────────────────────────────────────
    GlassPanel {
        id: slab
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(clock.y + clock.height + root._px(40),
                    Math.min(root._px(300), parent.height - height - root._px(110)))
        width: body.width + root._px(96)
        height: body.height + root._px(80)
        radius: root._px(26)
        onPicture: root._darkGlass
        popup: true

        Column {
            id: body
            anchors.centerIn: parent
            spacing: root._px(26)

            Column {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: root._px(4)
                // One line: what you do and on which host (S7, Marcello 01/12/2026: it was «Sign in»
                // over «FOGGY is locked»).
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    // Plain text: a name from the host, never markup (8.5.0, security review).
                    textFormat: Text.PlainText
                    text: root.hostName !== "" ? qsTr("Unlock %1").arg(root.hostName) : qsTr("Unlock")
                    color: root._text
                    font.family: Theme.family
                    font.pixelSize: root._px(30 * Theme.fontScale)
                    font.weight: Font.DemiBold
                }
            }

            // The dots grow with what has been typed. No empty placeholders: the client does
            // not know how long the PIN is, and drawing four boxes would claim it does.
            // ⚠️ In a box as wide as the pad (25/11/2026): with no digit the row is 0 wide, and a
            // Column skips an item of zero width — the slab lost the row and its spacing, and
            // grew at the first digit. The box keeps the slab one size from the first frame.
            Item {
              width: pad.width
              height: root._px(18)
              Row {
                anchors.centerIn: parent
                spacing: root._px(18)
                height: root._px(18)

                Repeater {
                    model: root.pinLength
                    Rectangle {
                        width: root._px(18)
                        height: width
                        radius: width / 2
                        anchors.verticalCenter: parent.verticalCenter
                        // "mute" is not the user's fault — no red.
                        color: root.state_ === "wrong" ? Theme.stageDanger : root._accent
                    }
                }
              }
            }

            Grid {
                id: pad
                anchors.horizontalCenter: parent.horizontalCenter
                columns: 3
                spacing: root._px(14)
                opacity: root._busy ? 0.35 : 1.0
                Behavior on opacity {
                    enabled: !Theme.reduceAnimations
                    NumberAnimation { duration: Theme.motionFast }
                }

                Repeater {
                    id: keys
                    model: 12
                    Item {
                        id: key

                        property string glyph  : index === 9  ? "⌫"
                                               : index === 10 ? "0"
                                               : index === 11 ? "✓"
                                               : String(index + 1)

                        width:  root._px(112)
                        height: root._px(80)

                        activeFocusOnTab: true
                        focus: index === 0
                        onActiveFocusChanged: if (activeFocus) root._focusedKey = index

                        // Flat (Marcello, 25/11/2026: «troppo volume»): one wash, no gradient, no
                        // shadow, no growth — the focus is the accent's tint and 2 px, the pointer
                        // brightens the wash.
                        Rectangle {
                            anchors.fill: parent
                            radius: root._px(18)
                            readonly property color _c: key.activeFocus ? Theme.accentFill : root._wash
                            readonly property real _a: key.activeFocus ? 0.24 : keyMouse.containsMouse ? 0.14 : 0.09
                            color: Qt.rgba(_c.r, _c.g, _c.b, _a)
                            // The 8.8.4 hairline at rest, as every control (25/11/2026); the focus has its own.
                            border.width: key.activeFocus ? 0 : 1
                            border.color: root._darkGlass ? Theme.stageLineHigh : Theme.lineHigh
                            FocusGlow { anchors.fill: parent; radius: parent.radius; visible: key.activeFocus; onPicture: root._darkGlass }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: key.glyph
                            // ✓ neutral like the other keys (S7, G4: the accent is the focus's)
                            color: root._text
                            font.family: Theme.family
                            font.pixelSize: root._px(index === 11 ? 30 : 32)
                            font.weight: key.activeFocus ? Font.DemiBold : Font.Medium
                        }

                        // keys.itemAt(), not pad.children[]: the Repeater is itself a child of the
                        // Grid, so the children list is offset from the delegate index.
                        //
                        // ⚠️ Pushing past an edge leaves the key UNaccepted (05/11/2026): the pad's
                        // navigation sound plays only for a key a control took (UiSound::noteKey,
                        // called from the unlock branch of gamepad.cpp), so the edge is silent, as
                        // at the end of a list. Nothing above the pad handles the arrows.
                        Keys.onLeftPressed:  function(event) { if (index % 3 > 0) keys.itemAt(index - 1).forceActiveFocus(); else event.accepted = false }
                        Keys.onRightPressed: function(event) { if (index % 3 < 2 && index + 1 < 12) keys.itemAt(index + 1).forceActiveFocus(); else event.accepted = false }
                        Keys.onUpPressed:    function(event) { if (index >= 3) keys.itemAt(index - 3).forceActiveFocus(); else event.accepted = false }
                        Keys.onDownPressed:  function(event) { if (index + 3 < 12) keys.itemAt(index + 3).forceActiveFocus(); else event.accepted = false }

                        // Return and Enter sign in from wherever the cursor is, as on the screen
                        // this stands in for (7.0.0, #35); they used to press the focused key, so
                        // Enter typed a 1. Space presses it — and so does A, which the session's
                        // input handler sends as Space for exactly this reason (gamepad.cpp).
                        Keys.onReturnPressed: if (!root._busy) root.submitPressed()
                        Keys.onEnterPressed:  if (!root._busy) root.submitPressed()
                        Keys.onSpacePressed:  root._press(index)

                        MouseArea {
                            id: keyMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: { key.forceActiveFocus(); root._press(index) }
                        }
                    }
                }
            }

            // One line, and only when there is something to say. Its room is always kept (25/11/2026):
            // it came and went with "Checking…", and the slab changed size with it.
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: pad.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                height: Math.ceil(fontMetrics.height)
                FontMetrics { id: fontMetrics; font.family: Theme.family; font.pixelSize: root._px(16 * Theme.fontScale) }
                // "mute" is not a wrong PIN and must never be worded as one. It means every check
                // came back with the host not answering at all — StreamTweak stopped, a network
                // blip — and the old code concluded "wrong" from it, so a correct PIN could be
                // rejected three times over a hiccup and end at "Too many attempts".
                text: root.state_ === "checking" ? qsTr("Checking…")
                    : root.state_ === "mute"     ? (root.withoutStreamTweak ? qsTr("StreamTweak has not answered yet · try again")
                                                                            : qsTr("The host stopped answering · try again"))
                    : root.state_ === "wrong"    ? qsTr("Wrong PIN · %1 of %2").arg(root.attempt).arg(root.maxAttempts)
                    : root.state_ === "blocked"  ? qsTr("Too many attempts")
                    : ""
                color: root.state_ === "checking" ? root._text2
                     : root._darkGlass ? Theme.stageWarning : Theme.warning
                font.family: Theme.family
                font.pixelSize: root._px(16 * Theme.fontScale)
            }
        }
    }

    // Same footer grammar as the launch curtain: the glyph the user's controller actually
    // shows, and the word for what it does.
    Row {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root._px(40)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: root._px(30)
        visible: SdlGamepadKeyNavigation.getConnectedGamepads() > 0

        Repeater {
            // A says what the key under the cursor does (S7, Marcello 01/12/2026: it was «Press»).
            model: [["A", root._focusedKey === 9 ? qsTr("Delete")
                        : root._focusedKey === 11 ? qsTr("Sign in")
                        : qsTr("Type")],
                    ["B", qsTr("Cancel")]]
            Row {
                spacing: root._px(10)
                PadGlyph {
                    anchors.verticalCenter: parent.verticalCenter
                    buttonKey: modelData[0]
                    label: modelData[0]
                    size: root._px(30)
                }
                StageText {
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData[1]
                    font.pixelSize: root._px(20 * Theme.fontScale)
                    color: root._darkGlass ? Theme.stageText : Theme.text
                    shadow: root._darkGlass
                }
            }
        }
    }

    onVisibleChanged: {
        if (!visible) return
        _now = new Date()          // the pad was built seconds ago; don't open on a stale clock
        var first = keys.itemAt(0)
        if (first) first.forceActiveFocus()
    }
}
