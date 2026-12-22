import QtQuick
import QtQuick.Shapes

import Theme 1.0
import InputHints 1.0

/*
 * The pieces the Guide's scenes are drawn with, as inline components: `GuideKit.Panel { }`. Always
 * the dark «stage» colours, whatever the theme — a scene is a picture, like the stream's overlays.
 * Sizes are scene units (GuideScene: 1080 high); no text under 26, which is about 15 px on the page.
 * ⚠️ Nothing here animates: a scene's movement is a function of its `t`.
 */
Item {
    component Floor: Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#0b1216" }
            GradientStop { position: 1; color: "#12262d" }
        }
    }
    // 1920 units in the middle of whatever width the scene has.
    component Frame: Item {
        width: 1920; height: 1080
        x: parent ? (parent.width - width) / 2 : 0
    }
    component Txt: Text {
        color: Theme.stageText
        font.family: Theme.family
        font.pixelSize: 30
        font.weight: Font.Medium
    }
    component Panel: Rectangle {
        radius: 20
        color: "#1a242a"
        border.color: "#30ffffff"
        border.width: 2
    }
    component Dot: Rectangle {
        width: 16; height: 16; radius: 8
        color: Theme.stageOnline
    }
    // A button or a chip: `hot` is the cursor, `sel` the chosen one.
    component Btn: Rectangle {
        id: btn
        property string label: ""
        property bool hot: false
        property bool sel: false
        property real px: 30
        width: btnT.implicitWidth + 56; height: 68; radius: 14
        color: sel || hot ? Qt.rgba(Theme.darkAccent.r, Theme.darkAccent.g, Theme.darkAccent.b, 0.22) : "#1fffffff"
        border.color: sel || hot ? "transparent" : "#30ffffff"; border.width: 2
        Txt { id: btnT; anchors.centerIn: parent; text: btn.label; font.pixelSize: btn.px }
        Rectangle {
            visible: btn.hot
            anchors.fill: parent; anchors.margins: -8
            radius: btn.radius + 8; color: "transparent"
            border.color: Theme.darkAccent; border.width: 4
        }
    }
    // A pad button, ringed while the scene holds it down — or its key, while the keyboard is in use,
    // as the app draws its own prompts (ActionHint). `kb` is that key; the usual ones by themselves.
    component Glyph: Item {
        id: gl
        property string key: "A"
        property string kb: ({ A: "Enter", B: "Esc", X: "X", Y: "Y", LB: "PgUp", RB: "PgDn", LT: "Q", RT: "E", DPADX: "◀ ▶" })[key] || ""
        property bool down: false
        property int size: 46
        readonly property bool _kb: !InputHints.padActive && kb !== ""
        readonly property Item _face: _kb ? cap : gg
        width: _kb ? cap.width : gg.implicitWidth; height: size
        PadGlyph { id: gg; visible: !gl._kb; anchors.centerIn: parent; buttonKey: gl.key; label: gl.key; size: gl.size }
        Key { id: cap; visible: gl._kb; anchors.centerIn: parent; label: gl.kb }
        Rectangle {
            visible: gl.down
            anchors.centerIn: parent
            width: gl._face.width + 16; height: gl._face.height + 16
            radius: gl._kb || gg.width > gg.height ? 18 : height / 2
            color: "transparent"; border.color: Theme.darkAccent; border.width: 5
        }
    }
    component Key: Rectangle {
        property string label: ""
        height: 48; width: Math.max(48, keyT.implicitWidth + 26); radius: 10
        color: "#1fffffff"; border.color: "#50ffffff"; border.width: 2
        Txt { id: keyT; anchors.centerIn: parent; text: parent.label; font.pixelSize: 26 }
    }
    // Off / On, as the app draws it.
    component Switch: Rectangle {
        id: sw
        property bool on: false
        width: 200; height: 64; radius: 14
        color: "#14ffffff"; border.color: "#30ffffff"; border.width: 2
        Rectangle {
            x: sw.on ? sw.width / 2 : 6; y: 6
            width: sw.width / 2 - 6; height: sw.height - 12; radius: 10
            color: Qt.rgba(Theme.darkAccent.r, Theme.darkAccent.g, Theme.darkAccent.b, 0.30)
        }
        Txt { x: sw.width / 4 - width / 2; anchors.verticalCenter: parent.verticalCenter; text: "Off"; font.pixelSize: 28; opacity: sw.on ? 0.6 : 1 }
        Txt { x: sw.width * 3 / 4 - width / 2; anchors.verticalCenter: parent.verticalCenter; text: "On"; font.pixelSize: 28; opacity: sw.on ? 1 : 0.6 }
    }
    // A screen on its stand; what is declared inside is on it, clipped.
    component Screen: Item {
        id: scr
        property string label: ""
        property bool lit: true
        default property alias content: inside.data
        width: 760; height: Math.round((width - 28) * 9 / 16) + 100      // 16:9 inside
        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: scr.height - 74; width: 90; height: 44; color: "#26323a" }
        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: scr.height - 34; width: 260; height: 14; radius: 7; color: "#26323a" }
        Rectangle { width: parent.width; height: scr.height - 72; radius: 18; color: "#0a0f12"; border.color: "#46545c"; border.width: 4 }
        Item {
            id: inside
            x: 14; y: 14; width: scr.width - 28; height: scr.height - 100
            clip: true
            visible: scr.lit
        }
        Txt { anchors.horizontalCenter: parent.horizontalCenter; y: scr.height + 10; text: scr.label; color: Theme.stageText2 }
    }
    // Windows' desktop, plain: a wallpaper and a taskbar.
    component Desktop: Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#1f5d86" }
            GradientStop { position: 1; color: "#123a57" }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: Math.max(26, parent.height * 0.06); color: "#d9141c22" }
        Row {
            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottomMargin: Math.max(26, parent.height * 0.06) * 0.22
            spacing: 10
            Repeater {
                model: ["#5ab6f0", "#e8b04a", "#6fcf97", "#c9d6dc"]
                Rectangle { width: Math.max(14, parent.parent.height * 0.034); height: width; radius: 4; color: modelData }
            }
        }
    }
    component Pointer: Shape {
        width: 36; height: 54
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "white"; strokeColor: "#101418"; strokeWidth: 2.5; joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M2 2 L2 42 L12 33 L19 50 L26 47 L19 31 L33 31 Z" }
        }
    }
}
