import QtQuick 2.15

import Theme 1.0

// A small badge of the dock (S1, 01/12/2026): 28 high, 10 each side, radius 8 (G8 D5) — a word with a
// dot, a tick, an icon from Windows' icon font or a small picture before it. Home's dock (HostStage's
// DockChip) and the host page's header (S21, 03/12/2026) draw the same one.
Item {
    id: dc
    property string text: ""
    property color dot: "transparent"
    property bool tick: false
    property url icon: ""          // a small picture before the word (Tailscale)
    property string glyph: ""      // or an icon from the icon font (video, bitrate, codec…)
    // On a picture: the stage's light words and glass, in both themes.
    property bool onPicture: true

    readonly property real _u: Theme.uiScale
    function _px(n) { return Math.round(n * _u) }
    readonly property string _iconFamily: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
                                          ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"
    readonly property color _fg:  onPicture ? Theme.stageText  : Theme.text
    readonly property color _fg2: onPicture ? Theme.stageText2 : Theme.text2

    height: Math.round(28 * Theme.k)
    width: dcRow.implicitWidth + Math.round(20 * Theme.k)
    ReliefFill {
        anchors.fill: parent
        radius: Math.round(8 * Theme.k)
        u: dc._u
        onPicture: dc.onPicture
    }
    Row {
        id: dcRow
        anchors.centerIn: parent
        spacing: dc._px(6)
        Rectangle {
            visible: dc.dot.a > 0 && !dc.tick
            anchors.verticalCenter: parent.verticalCenter
            width: dc._px(6); height: width; radius: width / 2
            color: dc.dot
        }
        Text {
            visible: dc.glyph.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: dc.glyph
            font.family: dc._iconFamily
            font.pixelSize: Math.round(14 * Theme.k)
            color: dc._fg2
        }
        Image {
            visible: dc.icon.toString().length > 0
            anchors.verticalCenter: parent.verticalCenter
            width: Math.round(14 * Theme.k); height: width
            source: dc.icon
            sourceSize.width: 64; sourceSize.height: 64
        }
        SuccessTick {
            visible: dc.tick
            anchors.verticalCenter: parent.verticalCenter
            size: dc._px(13)
            color: dc.dot
            Component.onCompleted: if (visible) play()
        }
        Text {
            visible: text.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: dc.text
            color: dc._fg
            font.family: Theme.family
            font.pixelSize: Theme.pxCaption
            font.weight: Font.Medium
        }
    }
}
