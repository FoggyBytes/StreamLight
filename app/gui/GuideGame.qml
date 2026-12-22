import QtQuick
import QtQuick.Shapes

// The invented game most of the Guide's scenes stream: a glider over hills. `k` is where it is, 0 to 1;
// each layer moves a whole number of tiles as k goes round, so there is no seam. At least 1920 x 1080.
Item {
    id: game
    property real k: 0
    clip: true

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0;  color: "#17233f" }
            GradientStop { position: 0.42; color: "#5a4a78" }
            GradientStop { position: 0.68; color: "#d98a6a" }
            GradientStop { position: 1.0;  color: "#f0bf86" }
        }
    }
    Rectangle { x: game.width * 0.29; y: 470; width: 230; height: 230; radius: 115; color: "#ffe3b0" }

    component Hills: Item {
        id: hl
        property color tone: "black"
        property real base: 700
        property real amp: 100
        property int waves: 2
        property int tiles: 1
        width: 5760; height: 1080
        x: -((game.k * tiles) % 1) * 1920
        // Built once: three tiles, periodic over one — two stay in view while it moves by one.
        readonly property var _line: {
            var p = [Qt.point(0, 1080)]
            for (var i = 0; i <= 720; i++) {
                var u = i / 240 * 2 * Math.PI
                p.push(Qt.point(i * 8, base - amp * (0.55 * Math.sin(u * waves)
                                                     + 0.30 * Math.sin(u * (waves * 2 + 1) + 1.3)
                                                     + 0.15 * Math.sin(u * waves * 5 + 0.4))))
            }
            p.push(Qt.point(5760, 1080))
            return p
        }
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath { strokeWidth: -1; fillColor: hl.tone; PathPolyline { path: hl._line } }
        }
    }
    Hills { tone: "#8a6284"; base: 690; amp: 110; waves: 2; tiles: 1 }
    Hills { tone: "#4d4468"; base: 800; amp: 90;  waves: 3; tiles: 2 }

    // Rings to fly through, at the near layer's speed.
    Repeater {
        model: 8
        Rectangle {
            readonly property real _x: ((index * 480 - game.k * 4 * 1920) % 3840 + 3840) % 3840
            x: _x - 40
            y: 500 + 70 * Math.sin(index * 1.57)
            width: 66; height: 92; radius: 33
            color: "transparent"; border.color: "#ffd98a"; border.width: 9
            opacity: _x < glider.x + 60 ? 0 : 0.95
        }
    }
    Item {
        id: glider
        x: game.width * 0.2
        y: 520 + 46 * Math.sin(game.k * 2 * Math.PI * 4)
        width: 200; height: 90
        rotation: 7 * Math.cos(game.k * 2 * Math.PI * 4)
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath { strokeWidth: -1; fillColor: "#f6f1e7"
                PathSvg { path: "M200 46 C160 26 90 26 34 38 L4 8 L18 44 L6 62 L40 56 C96 68 160 64 200 46 Z" } }
            ShapePath { strokeWidth: -1; fillColor: "#e4574f"
                PathSvg { path: "M128 44 L62 86 L40 86 L82 46 Z" } }
            ShapePath { strokeWidth: -1; fillColor: "#2d3350"
                PathSvg { path: "M152 34 C168 35 180 39 188 44 L150 45 Z" } }
        }
    }
    Hills { tone: "#1d2036"; base: 965; amp: 60; waves: 4; tiles: 4 }
}
