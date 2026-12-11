import QtQuick 2.15
import QtQuick.Controls 2.15
import Theme 1.0
import WindowMove 1.0

// "Steam also sends this controller as keyboard and mouse" (6.5.1, #24).
//
// Steam's Desktop Layout sends a controller's buttons as keys and clicks while SDL reads the
// same pad, so every press arrives twice — in the menus and, worse, in the game on the host.
// Nothing in the app can undo that for good; switching Steam to its Gamepad layout does. So
// the app says so: SdlGamepadKeyNavigation counts the pad/key pairs it matches and reports the
// third, once per launch (AppShell decides when it may be shown).
//
// Deliberately not a dialog: it asks nothing, takes no focus and goes away by itself after
// shownMs. It is not remembered either — it comes back on the next launch for as long as the
// layout is still Desktop, and stops by itself once it is not.
//
// 9.0.0 (S53, Marcello 09/12/2026): the app's notice (AppShell's themeNotice) in two lines —
// its glass, padding, corners and place, top centre under the header. It used to drop in over
// the host strip, with an amber stripe, an amber bar running down its 12 s and an amber pad icon
// (G4 D7: amber is for words and dots only) and a bold title.
Item {
    id: banner

    readonly property int shownMs: 12000

    // Only the Steam Controller of #24 is known to switch on a long press of Menu.
    property bool menuHoldSwitches: false

    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }

    property bool _shown: false

    function show(menuHold) {
        menuHoldSwitches = menuHold
        clock.restart()
        _shown = true
    }

    width: content.width + _px(46)
    height: content.height + _px(18)
    visible: opacity > 0
    opacity: _shown ? 1 : 0
    enabled: false   // nothing here takes input: the page under it keeps the pad and the focus

    Behavior on opacity {
        enabled: !Theme.reduceAnimations
        NumberAnimation { duration: Theme.motionBase; easing.type: Easing.OutCubic }
    }

    Rectangle {
        anchors.fill: parent
        radius: banner._px(8)
        // The popups' glass, as the app's notice; the words inside it.
        color: "transparent"
        GlassPanel { z: -1; anchors.fill: parent; radius: parent.radius; popup: true }

        Column {
            id: content
            anchors.centerIn: parent
            width: Math.max(title.implicitWidth, remedy.implicitWidth)
            spacing: banner._px(2)

            Label {
                id: title
                width: parent.width
                text: qsTr("Steam also sends this controller as keyboard and mouse")
                font.family: Theme.family
                font.pixelSize: Theme.pxBody
                font.weight: Font.DemiBold
                color: Theme.text
                horizontalAlignment: Text.AlignHCenter
            }

            // Words and the Menu glyph on one line: the button is drawn, not named (pad glyph rule).
            // Short enough for one line at every size.
            Row {
                id: remedy
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: banner._px(5)

                // S54 (10/12/2026): three pieces — words, glyph, words. One Label per word spread the
                // words apart (5 units between each instead of the font's own space).
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    color: Theme.text2
                    text: banner.menuHoldSwitches ? qsTr("Switch it to Gamepad (hold")
                                                  : qsTr("Switch it to Gamepad or launch StreamLight from Steam")
                }
                PadGlyph {
                    visible: banner.menuHoldSwitches
                    anchors.verticalCenter: parent.verticalCenter
                    buttonKey: "START"
                    label: "Menu"
                    size: banner._px(20)
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    font.family: Theme.family
                    font.pixelSize: Theme.pxSmall
                    color: Theme.text2
                    visible: banner.menuHoldSwitches
                    text: qsTr("for 3 s) or launch StreamLight from Steam")
                }
            }
        }
    }

    // Its time on screen. Held while the window is dragged like every other animation here —
    // with the basic render loop each frame is presented inside the move loop — and the time
    // on screen is held with it.
    NumberAnimation {
        id: clock
        target: banner
        property: "_clockFraction"
        from: 1
        to: 0
        duration: banner.shownMs
        paused: running && WindowMove.moving
        onFinished: banner._shown = false
    }
    property real _clockFraction: 1
}
