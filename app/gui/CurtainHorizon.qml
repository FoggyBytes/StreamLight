import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import Theme 1.0
import WindowMove 1.0

/*
 * The launch and quit curtain's foreground. StreamSegue and QuitSegue both draw it, so the two
 * screens that frame a stream stay one design; the background is CurtainBackdrop, under it.
 *
 * 7.0.0 ("Horizon", 13/10/2026, docs/mockups/tenda) gave it its parts; 9.0.0 (plan phase 7,
 * variant A «Wallpaper» of docs/mockups/vetro/TendeVetroMockup.qml, chosen 23/11/2026) put them
 * on the game's wallpaper:
 *
 *   top left      the host and what this stream will be, as flat chips with the 8.8.4 hairline
 *   lower left    the game's LOGO — its name when there is none — one status line, an amber
 *                 line when something is slow. No cover and no kicker (NOW STARTING / QUITTING):
 *                 the wallpaper already says which game
 *   the bottom    S49 (08/12/2026, Marcello, variant C «Filo» of docs/mockups/tende-animazione):
 *   edge          a thread along the whole bottom edge that moves on for the whole launch, and by
 *                 the status a ring that fills with it plus «2 / 3». It replaced the step bar
 *                 (a segment per step, a light running back and forth on the current one) and the
 *                 dot breathing by the status — the two things Marcello did not like
 *
 * Dark in both themes, with the dark theme's accent (Theme.darkAccent, as the in-stream
 * overlays): the light theme's darker accent sinks into the picture.
 *
 * Everything is sized from the screen's height, so the same layout holds from a handheld to a 4K
 * TV. `rise` (0 → 1) is the entrance, driven by the screen: the chips, the block and the thread come
 * up out of the black one after the other.
 *
 * ⚠️ Every animation that loops here pauses while the window is dragged and is off under Reduce
 * animations, as all of the app's looping animations must (§76.2).
 */
Item {
    id: root

    property string hostName: ""
    // What the stream will be: [{ glyph, text }] (Session.streamBadges), and the host's link,
    // { glyph, text } or null — handed in by whoever launched (Home's dock or the host page).
    property var    badges: []
    property var    hostBadge: null
    // GameArt.logo(), a file URL — or "" for the name in words.
    property string logo: ""
    property string gameName: ""
    property string status: ""
    property string detail: ""
    property string amber: ""
    // busy | done | bad | quit (a quit: the ring stays empty — nothing is coming)
    property string tone: "busy"
    // The steps (Connect, Launch and Load only when the launch waits); empty hides the thread
    // and the count. Only their number is drawn since S49.
    property var    segments: []
    // Index of the segment under way; segments.length (or more) = all done.
    property int    stage: 0
    property real   rise: 1

    readonly property real _h: height > 0 ? height : 1080
    readonly property real _u: _h / 1080          // 1 = one pixel of the 1080p mockup
    readonly property bool _loop: !Theme.reduceAnimations
    readonly property color _accent: Theme.darkAccent

    // S49: how far the launch has come, 0..1 and continuous — the steps done, plus the current one
    // running towards 90 % of its share while it lasts (it slows as it nears the end, and
    // completes when the step does).
    property real _stepRun: 0
    NumberAnimation {
        id: stepRun
        target: root; property: "_stepRun"
        from: 0; to: 0.9; duration: 2600; easing.type: Easing.OutCubic
        paused: running && WindowMove.moving
    }
    onStageChanged: {
        _stepRun = 0
        if (_loop && stage < segments.length) stepRun.restart()
    }
    Component.onCompleted: if (_loop && segments.length > 0) stepRun.restart()
    readonly property real progress: segments.length === 0 ? 0
        : Math.min(1, (Math.min(stage, segments.length)
                       + (stage < segments.length ? _stepRun : 0)) / segments.length)
    // Shown smoothly, so a step completing slides the thread on rather than jumping it.
    property real _shown: progress
    Behavior on _shown { enabled: root._loop; NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }

    function _phase(from) { return Math.max(0, Math.min(1, (rise - from) / 0.55)) }
    function _ease(p) { return 1 - Math.pow(1 - p, 3) }

    // ── Badges, top left ─────────────────────────────────────────────────────
    // 10/12/2026 (Marcello: «allineali»): the badges of Home's dock and the host page (DockBadge),
    // grouped the same way — the host with its dot, what this stream will be (picture · bitrate ·
    // codec · audio, each with its icon, from Session.streamBadges), then a dot and the host's
    // link. Until then a chip of its own, 34 tall, one bare word per setting and no link.
    Row {
        id: chips
        x: Math.round(86 * root._u)
        y: Math.round(64 * root._u)
        spacing: Math.round(8 * Theme.k)
        opacity: root._ease(root._phase(0))
        visible: root.hostName !== "" || root.badges.length > 0

        DockBadge { visible: root.hostName !== ""; text: root.hostName; dot: Theme.stageOnline }
        Repeater {
            model: root.badges
            delegate: DockBadge { required property var modelData; text: modelData.text; glyph: modelData.glyph }
        }
        Text {
            visible: root.hostBadge !== null && root.hostBadge !== undefined && root.badges.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: "·"
            color: Theme.stageText2
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
            font.bold: true
        }
        DockBadge {
            visible: root.hostBadge !== null && root.hostBadge !== undefined
            text: visible ? root.hostBadge.text : ""
            glyph: visible ? root.hostBadge.glyph : ""
        }
    }

    // ── The block, lower left ────────────────────────────────────────────────
    Column {
        id: block
        readonly property real _p: root._ease(root._phase(0.12))
        x: Math.round(100 * root._u) - (1 - _p) * root._h * 0.035
        opacity: _p
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Math.round(120 * root._u)
        width: parent.width - Math.round(200 * root._u)
        spacing: Math.round(18 * root._u)

        // The logo, or the name in words.
        Item {
            width: Math.min(parent.width, Math.round(640 * root._u))
            height: Math.round(170 * root._u)
            Image {
                id: logoImage
                anchors.fill: parent
                visible: root.logo !== "" && status === Image.Ready
                source: root.logo
                fillMode: Image.PreserveAspectFit
                horizontalAlignment: Image.AlignLeft
                verticalAlignment: Image.AlignBottom
                asynchronous: true
                sourceSize.width: 640
                layer.enabled: visible
                layer.effect: MultiEffect {
                    shadowEnabled: true; shadowColor: "#000000"
                    shadowOpacity: 0.45; shadowBlur: 0.6; shadowVerticalOffset: 3
                }
            }
            StageText {
                visible: !logoImage.visible
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                width: block.width
                // Plain text: a name from the host, never markup (8.5.0, security review).
                textFormat: Text.PlainText
                text: root.gameName
                font.pixelSize: Math.round(62 * Theme.fontScale * root._u)
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }

        // The status: a ring that fills as the launch goes on — green once it is done, empty on a
        // quit, gone when it failed (the red words say that) — the count of the step, and the
        // words, which change with a cross-fade (S49: they used to rise into place).
        Item {
            width: parent.width
            height: Math.max(statusText.implicitHeight, ring.height)

            Item {
                id: ring
                visible: root.tone !== "bad"
                anchors.verticalCenter: parent.verticalCenter
                width: Math.round(26 * root._u); height: width
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.width: Math.max(2, Math.round(3 * root._u))
                    border.color: Qt.rgba(Theme.stageText.r, Theme.stageText.g, Theme.stageText.b, 0.18)
                }
                Shape {
                    anchors.fill: parent
                    visible: root.segments.length > 0
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: root.tone === "done" ? Theme.stageOnline : root._accent
                        strokeWidth: Math.max(2, Math.round(3 * root._u))
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        PathAngleArc {
                            centerX: ring.width / 2; centerY: ring.height / 2
                            radiusX: ring.width / 2 - Math.max(1, 1.5 * root._u)
                            radiusY: ring.height / 2 - Math.max(1, 1.5 * root._u)
                            startAngle: -90
                            sweepAngle: 360 * root._shown
                        }
                    }
                }
            }

            StageText {
                id: stepCount
                visible: root.segments.length > 0 && root.stage < root.segments.length && root.tone !== "bad"
                anchors.left: ring.right
                anchors.leftMargin: Math.round(12 * root._u)
                anchors.verticalCenter: parent.verticalCenter
                text: (root.stage + 1) + " / " + root.segments.length
                secondary: true
                font.pixelSize: Math.round(19 * Theme.fontScale * root._u)
                font.weight: Font.Medium
            }

            // The words that are leaving, fading out under the new ones.
            StageText {
                id: oldStatus
                anchors.left: statusText.left
                anchors.verticalCenter: statusText.verticalCenter
                opacity: 0
                visible: text !== ""
                font.pixelSize: statusText.font.pixelSize
            }
            StageText {
                id: statusText
                anchors.left: stepCount.visible ? stepCount.right : ring.visible ? ring.right : parent.left
                anchors.leftMargin: stepCount.visible || ring.visible ? Math.round(16 * root._u) : 0
                anchors.verticalCenter: parent.verticalCenter
                text: root.status
                color: root.tone === "bad" ? Theme.stageDanger : Theme.stageText
                font.pixelSize: Math.round(24 * Theme.fontScale * root._u)
                property string _last: ""
                onTextChanged: function() {
                    if (root._loop && statusText._last !== "") {
                        oldStatus.text = statusText._last
                        statusSwap.restart()
                    }
                    statusText._last = statusText.text
                }
                ParallelAnimation {
                    id: statusSwap
                    // Gone once it has faded, so nothing is left under the new words.
                    onFinished: oldStatus.text = ""
                    NumberAnimation { target: oldStatus; property: "opacity"; from: 1; to: 0; duration: Theme.motionBase }
                    NumberAnimation { target: statusText; property: "opacity"; from: 0; to: 1; duration: Theme.motionBase; easing.type: Easing.OutCubic }
                }
            }

            StageText {
                anchors.left: statusText.right
                anchors.leftMargin: Math.round(12 * root._u)
                anchors.baseline: statusText.baseline
                visible: root.detail !== ""
                text: "·  " + root.detail
                secondary: true
                font.pixelSize: Math.round(19 * Theme.fontScale * root._u)
            }
        }

        // Amber, one line: a link that did not switch, a launch taking long, a host not
        // answering. None of them stops anything, so none of them looks like an error.
        // S49: no «⚠» — the amber says it, as the app's other notices.
        StageText {
            visible: root.amber !== ""
            text: root.amber
            color: Theme.stageWarning
            font.pixelSize: Math.round(19 * Theme.fontScale * root._u)
        }
    }

    // ── The thread, along the bottom edge (S49, variant C «Filo») ────────────
    Rectangle {
        id: thread
        visible: root.segments.length > 0
        opacity: root._ease(root._phase(0.24))
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Math.max(3, Math.round(4 * root._u))
        color: Qt.rgba(Theme.stageText.r, Theme.stageText.g, Theme.stageText.b, 0.10)

        Rectangle {
            height: parent.height
            width: parent.width * root._shown
            color: root.tone === "done" ? Theme.stageOnline : root._accent
            Behavior on color { enabled: root._loop; ColorAnimation { duration: Theme.motionSlow } }
            // A lighter tip marks where the launch has got to, while it is still going.
            Rectangle {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: Math.round(60 * root._u)
                height: parent.height
                visible: root.tone === "busy"
                opacity: 0.6
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: "transparent" }
                    GradientStop { position: 1.0; color: "#ffffff" }
                }
            }
        }
    }
}
