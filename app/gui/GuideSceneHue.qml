import QtQuick

import Theme 1.0

// Who has the lights. Facts: the section's Hue Sync tab (HostSectionScreen.huePage: «Wait while the
// lights are in use», «Take back» restarts Hue Sync on this device); a Hue bridge streams for one at a
// time, and who is ousted does not resume by itself (§103).
GuideScene {
    id: sc

    stills: [3600, 7400, 11900]
    readonly property bool mine: step === 0 ? t < 2400 : step === 1 ? true : t > 10900
    readonly property bool waits: step === 1 && t > 5600
    function pressed(s, i) { return s === 2 && taps([10400]) }
    readonly property var tones: ["#ff6b8b", "#ffb35c", "#7ddc9a", "#6ab6ff", "#b48cff"]

    // the glow on the wall behind a screen
    component Glow: Rectangle {
        property rect box
        x: box.x - 54; y: box.y - 54; width: box.width + 108; height: box.height + 108; radius: 70
        gradient: Gradient { orientation: Gradient.Horizontal
            GradientStop { position: 0;   color: sc.tones[Math.floor(sc.t / 900) % 5] }
            GradientStop { position: 0.5; color: sc.tones[Math.floor(sc.t / 900 + 2) % 5] }
            GradientStop { position: 1;   color: sc.tones[Math.floor(sc.t / 900 + 3) % 5] } }
    }

    GuideKit.Floor {}
    Glow { box: duo.hostBox; opacity: sc.mine ? 0 : 0.55 }
    Glow { box: duo.hereBox; opacity: sc.mine ? 0.55 : 0 }
    GuideDuo {
        id: duo
        anchors.fill: parent
        // Whoever has the lights is in front.
        front: sc.swap(1, [[2100, 0], [4500, 1], [9000, 0], [10700, 1]])
        maxWidth: 1120; gap: 330; side: 130; middle: 410; nameGap: 70
        hostState: !sc.mine ? "Has the lights" : sc.waits ? "Waits · the lights are in use" : sc.step === 2 ? "Lost the lights" : "Hue Sync is off"
        hereState: sc.mine ? "Has the lights" : "Lost the lights"
        hostTone: !sc.mine ? Theme.stageOnline : sc.waits ? Theme.stageWarning : Theme.stageOffline
        hereTone: sc.mine ? Theme.stageOnline : Theme.stageOffline
        hostFace: Component { GuideKit.Desktop {} }
        hereFace: Component { GuideGame { width: 1920; height: 1080; k: sc.t / sc.loop } }
    }
    GuideKit.Panel {
        x: (duo.hostBox.x + duo.hostBox.width + duo.hereBox.x - width) / 2; y: 310; width: 200; height: 200; radius: 40
        GuideKit.Dot { anchors.horizontalCenter: parent.horizontalCenter; y: 50; width: 54; height: 54; radius: 27; color: "transparent"; border.color: Theme.darkAccent; border.width: 6 }
        GuideKit.Txt { anchors.horizontalCenter: parent.horizontalCenter; y: 126; text: "Bridge"; font.pixelSize: 32 }
    }
    GuideKit.Frame {
        GuideKit.Btn { visible: sc.step === 2; anchors.horizontalCenter: parent.horizontalCenter; y: 900; height: 86; px: 38; label: "Take back"; hot: true }
        GuideKit.Panel {
            visible: sc.step === 1
            anchors.horizontalCenter: parent.horizontalCenter; y: 890; width: 900; height: 110
            GuideKit.Txt { x: 40; anchors.verticalCenter: parent.verticalCenter; text: "Wait while the lights are in use"; font.pixelSize: 36 }
            GuideKit.Switch { x: 660; anchors.verticalCenter: parent.verticalCenter; on: sc.t > 5200 }
        }
    }
}
