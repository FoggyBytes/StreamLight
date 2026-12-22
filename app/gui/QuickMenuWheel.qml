import QtQuick

import Theme 1.0

/*
 * ── The Quick menu, drawn in QML (OverlayManager::buildWheelSurface, 9.2.0) ─────────────────────
 *
 * The stream's own wheel is painted in C++ over the video; this is its picture inside the app —
 * the preview of Settings → Overlay and the Guide's scene. One drawing for both, on the overlays'
 * units: 1 = 1 px at 1080p. Always the overlays' dark colours and the dark theme's accent.
 *
 * `selected` the command chosen; `prompts` the row under the wheel, which the stream has and the
 * preview leaves out.
 */
Rectangle {
    id: qmw

    property int  selected: 0
    property bool prompts: false

    // ⚠️ The same eight, in the same order, as k_Commands in streaming/video/quickmenuoverlay.cpp:
    // a change there goes here too.
    readonly property var items: [
        ["Task view", ["Win", "Tab"]], ["Switch window", ["Alt", "Tab"]],
        ["Game Bar", ["Win", "G"]], ["Task Manager", ["Ctrl", "Shift", "Esc"]],
        ["Close window", ["Alt", "F4"]], ["Fullscreen", ["Alt", "Enter"]],
        ["Copy", ["Ctrl", "C"]], ["Paste", ["Ctrl", "V"]]
    ]
    readonly property real _ringR: 228
    readonly property real _tileW: 152
    readonly property real _tileH: 62
    readonly property real _wheelH: 2 * _ringR + _tileH + 16
    readonly property color _text:  "#f3f7f8"
    readonly property color _text2: "#a2b2ba"
    readonly property color _line:  "#14ffffff"

    width: 2 * _ringR + _tileW + 16 + 44
    height: 22 + 30 + 14 + _wheelH + 22 + (prompts ? 44 : 0)
    radius: 24
    color: "#f00f1519"
    border.color: "#40ffffff"
    border.width: 1.25

    component WheelKeys: Row {
        property var keys: []
        spacing: 4
        Repeater {
            model: parent.keys
            delegate: Rectangle {
                height: 20
                width: Math.max(20, wkT.implicitWidth + 10)
                radius: 5
                color: "#12f3f7f8"
                border.color: "#2ef3f7f8"
                border.width: 1
                Text {
                    id: wkT
                    anchors.centerIn: parent
                    text: modelData
                    color: qmw._text
                    font.family: "JetBrains Mono"
                    font.pixelSize: 12
                }
            }
        }
    }

    Text {
        x: 22; y: 22
        height: 30
        verticalAlignment: Text.AlignVCenter
        text: "Quick menu"
        color: qmw._text
        font.family: Theme.family
        font.pixelSize: 20
        font.weight: Font.DemiBold
    }

    Item {
        id: wheelArea
        x: 22; y: 22 + 30 + 14
        width: parent.width - 44
        height: qmw._wheelH
        readonly property real cx: width / 2
        readonly property real cy: height / 2

        Rectangle {
            x: wheelArea.cx - width / 2; y: wheelArea.cy - height / 2
            width: (qmw._ringR + 30) * 2; height: width; radius: width / 2
            color: "#08f3f7f8"
            border.color: qmw._line
            border.width: 1
        }
        Rectangle {
            x: wheelArea.cx - width / 2; y: wheelArea.cy - height / 2
            width: 176; height: width; radius: width / 2
            color: "#f50f1519"
            border.color: "#30ffffff"
            border.width: 1
            Column {
                anchors.centerIn: parent
                spacing: 10
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qmw.items[qmw.selected][0]
                    color: qmw._text
                    font.family: Theme.family
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                }
                WheelKeys { anchors.horizontalCenter: parent.horizontalCenter; keys: qmw.items[qmw.selected][1] }
            }
        }
        Repeater {
            model: qmw.items
            delegate: Rectangle {
                readonly property bool _cur: index === qmw.selected
                readonly property real _a: index / qmw.items.length * 2 * Math.PI
                x: wheelArea.cx + Math.sin(_a) * qmw._ringR - width / 2
                y: wheelArea.cy - Math.cos(_a) * qmw._ringR - height / 2
                width: qmw._tileW
                height: qmw._tileH
                radius: 12
                color: "#fa141b20"
                border.color: qmw._line
                border.width: 1
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 7
                    height: 22
                    verticalAlignment: Text.AlignVCenter
                    text: modelData[0]
                    color: _cur ? qmw._text : qmw._text2
                    font.family: Theme.family
                    font.pixelSize: 16
                    font.weight: _cur ? Font.DemiBold : Font.Medium
                }
                WheelKeys {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: parent.height - 9 - 20
                    keys: modelData[1]
                }
                // The chosen one: the focus line outside the tile.
                Rectangle {
                    visible: _cur
                    anchors.fill: parent
                    anchors.margins: -4
                    radius: 16
                    color: "transparent"
                    border.color: Theme.darkAccent
                    border.width: 2
                }
            }
        }
    }

    Row {
        visible: qmw.prompts
        x: 22
        y: qmw.height - 22 - 26
        spacing: 22
        Repeater {
            model: [["RSMOVE", "Choose"], ["A", "Send"], ["B", "Close"]]
            delegate: Row {
                spacing: 7
                PadGlyph { buttonKey: modelData[0]; size: 24; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData[1]
                    color: qmw._text2
                    font.family: Theme.family
                    font.pixelSize: 15
                    font.weight: Font.Medium
                }
            }
        }
    }
}
