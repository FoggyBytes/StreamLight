import QtQuick
import QtQuick.Effects

// The cover (or, `wide`, the wallpaper) of a game that does not exist, for the Guide's scenes.
Item {
    id: cv
    property int  kind: 0
    property bool wide: false
    property real radius: wide ? 0 : 14
    property bool named: !wide
    readonly property string name: _n[kind] || ""
    readonly property var _n: ["Glider", "Tidewater", "Iron Vale", "Moonrail", "Harvest Row", "Neon Drift", "Deepfall",
                               "Desktop", "Big Picture"]
    readonly property var _a: ["#17233f", "#0b3c5d", "#2b2b33", "#1b1440", "#2f5d3a", "#2a0a3a", "#050b18", "#174766", "#1b2838"]
    readonly property var _b: ["#d98a6a", "#3aa6b9", "#8d6b4f", "#6a4fb5", "#e2b04a", "#ff4f9a", "#1f4fa0", "#2f86b8", "#4a6a86"]
    readonly property var _c: ["#ffe3b0", "#e9f6f2", "#d9b48a", "#f1ecff", "#fff1c9", "#ffd36e", "#7fd0ff", "#ffffff", "#ffffff"]
    readonly property bool _app: kind >= 7

    Item {
        anchors.fill: parent
        clip: cv.radius === 0
        layer.enabled: cv.radius > 0
        layer.effect: MultiEffect {
            autoPaddingEnabled: false
            maskEnabled: true; maskSource: mask; maskThresholdMin: 0.5; maskSpreadAtMin: 1.0
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: cv._a[cv.kind] }
                GradientStop { position: 1; color: cv._b[cv.kind] }
            }
        }
        Rectangle {     // a sun, a moon, a lamp
            visible: !cv._app
            readonly property real d: Math.min(cv.width, cv.height) * (0.30 + (cv.kind * 7 % 4) * 0.05)
            width: d; height: d; radius: d / 2
            // Wide: on the right, clear of the title the scenes write on the left.
            x: cv.wide ? cv.width * (0.56 + (cv.kind % 3) * 0.05) : Math.min(cv.width * (0.16 + (cv.kind * 5 % 7) * 0.08), cv.width * 0.92 - d); y: cv.height * (0.14 + (cv.kind * 3 % 4) * 0.07)
            color: cv._c[cv.kind]; opacity: 0.92
        }
        Repeater {      // peaks
            model: cv._app ? 0 : 3
            Rectangle {
                readonly property real d: Math.max(cv.width, cv.height) * (0.42 + ((index + cv.kind) % 3) * 0.10)
                width: d; height: d; rotation: 45; antialiasing: true
                x: cv.width * (index * 0.42 - 0.06) - d / 2; y: cv.height * (0.86 + ((index * 2 + cv.kind) % 3) * 0.07) - d * 0.28
                color: Qt.darker(cv._a[cv.kind], 1.0 + index * 0.25)
            }
        }
        Rectangle {     // an app: a window
            visible: cv._app
            width: Math.min(cv.width, cv.height) * 0.5; height: width * 0.7; radius: 8
            x: (cv.width - width) / 2; y: cv.height * 0.24
            color: "transparent"; border.color: cv._c[cv.kind]; border.width: Math.max(3, width * 0.05)
            Rectangle { x: parent.border.width; y: parent.border.width; width: parent.width - 2 * x; height: parent.height * 0.18; color: "#80ffffff" }
        }
        Rectangle {
            visible: cv.named
            anchors.bottom: parent.bottom; width: parent.width; height: nameT.implicitHeight + 22
            color: "#8c060a0d"
            GuideKit.Txt {
                id: nameT
                anchors.centerIn: parent
                width: parent.width - 12; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                text: cv.name; font.pixelSize: Math.max(18, Math.min(28, cv.width * 0.125)); font.weight: Font.DemiBold
            }
        }
    }
    Item { id: mask; anchors.fill: parent; visible: false; layer.enabled: true; Rectangle { anchors.fill: parent; radius: cv.radius } }
}
