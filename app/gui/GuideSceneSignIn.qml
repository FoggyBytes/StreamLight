import QtQuick
import QtQuick.Shapes

import Theme 1.0

// StreamLight at the Windows sign-in, with a choice. Facts: StartupSplash (countdownSecs 10, A and B,
// any button stops the countdown), SignInLaunch (holding: no host is contacted before the choice;
// «Windows desktop» = StreamLight closes).
GuideScene {
    id: sc

    stills: [3600, 6200, 11900]
    readonly property bool splash: t > 2000 && t < 7900 || t >= 9000 && t < 10900
    // Ten seconds, a little faster than they pass.
    readonly property real secs: step === 2 ? 8 : Math.max(0, 10 - Math.max(0, Math.min(t, 7700) - 2300) / 1000 * 1.2)
    function pressed(s, i) { return s === 1 ? taps([7700]) : s === 2 ? taps([10700]) : false }

    Rectangle {
        anchors.fill: parent; color: "#1c4460"; visible: sc.t <= 2000
        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 260; width: 220; height: 220; radius: 110; color: "#8fb4c8" }
        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 520; text: "Marta"; font.pixelSize: 64 }
        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 630; text: sc.t > 900 ? "Welcome" : "••••"; font.pixelSize: 44; color: "#d0e2ec" }
    }
    Rectangle {
        anchors.fill: parent; visible: sc.splash
        gradient: Gradient { GradientStop { position: 0; color: "#050b0d" } GradientStop { position: 1; color: "#10242a" } }
        Item {
            anchors.horizontalCenter: parent.horizontalCenter; y: 150; width: 300; height: 300
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath { strokeColor: "#26ffffff"; strokeWidth: 10; fillColor: "transparent"
                    PathAngleArc { centerX: 150; centerY: 150; radiusX: 140; radiusY: 140; startAngle: 0; sweepAngle: 360 } }
                ShapePath { strokeColor: Theme.darkAccent; strokeWidth: 10; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                    PathAngleArc { centerX: 150; centerY: 150; radiusX: 140; radiusY: 140; startAngle: -90; sweepAngle: 360 * sc.secs / 10 } }
            }
            Image { anchors.centerIn: parent; width: 170; height: 170; source: "qrc:/streamlight.ico"; sourceSize: Qt.size(340, 340); visible: status === Image.Ready }
        }
        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 510; text: "STREAMLIGHT"; font.pixelSize: 76; font.weight: Font.DemiBold; font.letterSpacing: 14 }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; y: 690; spacing: 40
            Repeater {
                model: [["A", "Start StreamLight"], ["B", "Windows desktop"]]
                Rectangle {
                    width: lab.x + lab.width + 38; height: 104; radius: 18; color: "#1fffffff"; border.color: "#40ffffff"; border.width: 2
                    GuideKit.Glyph { id: face; x: 34; anchors.verticalCenter: parent.verticalCenter; key: modelData[0]; size: 54; down: sc.step === index + 1 && sc.pressed(sc.step, 0) }
                    GuideKit.Txt { id: lab; x: face.x + face.width + 24; anchors.verticalCenter: parent.verticalCenter; text: modelData[1]; font.pixelSize: 40 }
                }
            }
        }
        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 850; visible: sc.step < 2; text: "StreamLight opens in " + Math.ceil(sc.secs) + " s"; color: Theme.stageText2; font.pixelSize: 36 }
    }
    Item {
        anchors.fill: parent; visible: sc.t >= 7900 && sc.t < 9000
        GuideCover { anchors.fill: parent; wide: true; kind: 0 }
        Rectangle { anchors.fill: parent; color: "#70060a0d" }
        GuideKit.Txt { x: 140; y: 380; text: "Glider"; font.pixelSize: 110; font.weight: Font.DemiBold }
        GuideKit.Btn { x: 140; y: 560; label: "Play"; hot: true; height: 86; px: 38 }
    }
    GuideKit.Desktop { visible: sc.t >= 10900 }
}
