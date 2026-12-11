import QtQuick
import Theme 1.0
import WindowMove 1.0

/*
 * ── The curtain's background (9.0.0, plan phase 7, variant A «Wallpaper») ───────────────────
 *
 * docs/mockups/vetro/TendeVetroMockup.qml, variant A (chosen 23/11/2026): the game's wallpaper —
 * the one the host page shows (GameArt.hero) — full screen, growing a touch larger while the
 * launch goes on and darker at each step, so the screen sinks towards the black the stream
 * window will come out of. Shaded from the left (where the logo and the status stand) and from
 * the foot (the step bar), so the light words read on any picture.
 *
 * No wallpaper: the game's blurred cover, as the host page and the 7.0.0 curtain draw it
 * (CoverAmbient), on the app's dark floor. Nothing at all (a CLI launch, a cover still missing):
 * the dark floor alone.
 *
 * Dark in both themes, like the curtain it stands under (7.0.0).
 *
 * ⚠️ The slow zoom loops nowhere but runs once; it pauses while the window is dragged and is off
 * under Reduce animations (§76.2, §9.5).
 */
Item {
    id: cb

    // GameArt.hero(), a file URL — or "".
    property string hero: ""
    property url boxArt: ""
    // 0..1: how dark the picture is (the screen raises it step by step).
    property real darkness: 0.2
    // Whether the screen is up: the zoom only runs while it is.
    property bool running: true

    readonly property bool showingWallpaper: wall.status === Image.Ready && hero !== ""

    AmbientBackground { anchors.fill: parent; dark: true; waves: false }

    CoverAmbient {
        anchors.fill: parent
        source: cb.showingWallpaper ? "" : cb.boxArt
    }

    Image {
        id: wall
        anchors.fill: parent
        source: cb.hero
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignTop
        asynchronous: true
        cache: false
        sourceSize.width: 1920
        smooth: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { enabled: !Theme.reduceAnimations; NumberAnimation { duration: Theme.motionSlow } }

        scale: 1.04
        NumberAnimation on scale {
            running: cb.running && !Theme.reduceAnimations && wall.status === Image.Ready
            paused: running && WindowMove.moving
            from: 1.04; to: 1.08
            duration: 30000
            easing.type: Easing.OutCubic
        }
    }

    // Darker at each step.
    Rectangle {
        anchors.fill: parent
        visible: cb.showingWallpaper
        color: "#000000"
        opacity: cb.darkness
        Behavior on opacity { enabled: !Theme.reduceAnimations; NumberAnimation { duration: 900; easing.type: Easing.InOutSine } }
    }
    // From the left, where the words are…
    Rectangle {
        anchors.fill: parent
        visible: cb.showingWallpaper
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: "#b0000000" }
            GradientStop { position: 0.5; color: "#40000000" }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }
    // …and from the foot, where the steps are.
    Rectangle {
        visible: cb.showingWallpaper
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: parent.height * 0.41
        gradient: Gradient {
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 1.0; color: "#c0000000" }
        }
    }
}
