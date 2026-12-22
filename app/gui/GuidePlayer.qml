import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Window

import Theme 1.0
import InputHints 1.0
import WindowMove 1.0

/*
 * ── The lesson on show (Settings → Guide) ───────────────────────────────────────────────────────
 *
 * As the move list of an action game: the scene at the top, edge to edge, and under it the sequence
 * — the buttons, what they do, a line of explanation — with the step the scene is showing lit.
 * Marcello, 22/12/2026: the sequence is variant A of docs/mockups/guida, on the page beside the list
 * rather than in a window of its own.
 *
 * This holds the only clock (a scene is a function of its `t`). It stands still while paused, with
 * the page out of sight, the window inactive or being dragged (G3 D7), and under Reduce animations,
 * where a still per step takes its place every 4 s.
 */
Item {
    id: player

    property var  lesson: null
    property bool shown: true
    property bool paused: false
    signal go()

    // For the capture tool: the scene held at this moment, in ms.
    property real devTime: -1

    // The lesson's words and buttons for what is in the user's hands: the pad's, or the keyboard's
    // where a step has them. A step without keys of its own keeps the pad's buttons (the Quick menu,
    // Mouse control: there is no other way to them).
    // ⚠️ Chosen here and not in GuideCatalog: the list is built on the lessons, and rebuilding it when
    // the user goes from pad to keyboard would take the focus off the row.
    readonly property bool _kb: !InputHints.padActive
    readonly property var _steps: !lesson ? [] : lesson.steps.map(function(s) {
        return player._kb && s.kb
            ? { title: s.title, desc: s.kbDesc || s.desc, off: s.kbOff === true,
                keys: s.kb.map(function(k) { return { pad: "", key: k } }) }
            : { title: s.title, desc: s.desc, off: s.off === true,
                keys: s.keys.map(function(p) { return { pad: p, key: "" } }) }
    })
    readonly property var _counts: _steps.length === 3 ? _steps.map(function(s) { return s.keys.length }) : [0, 0, 0]
    on_CountsChanged: if (_scene) _scene.keyCounts = _counts

    // Two places for a scene: the next one is built under the one on show, which then fades away.
    property int _front: 0
    readonly property var  _scene: _front === 0 ? sceneA.item : sceneB.item
    readonly property bool _still: Theme.reduceAnimations || devTime >= 0

    onLessonChanged: { paused = false; devTime = -1; _load() }
    onShownChanged: _load()
    Component.onCompleted: _load()
    function _load() {
        var now = _front === 0 ? sceneA : sceneB
        var next = _front === 0 ? sceneB : sceneA
        if (!shown || !lesson) { leave.stop(); sceneA.source = ""; sceneB.source = ""; return }
        var src = Qt.resolvedUrl(lesson.scene)
        if (now.source.toString() === src.toString()) return     // the same lesson, its shortcuts re-read
        next.source = ""                                         // from its first moment, whatever it held
        next.opacity = 1
        next.source = src
        _front = 1 - _front
        leave.stop()
        if (Theme.reduceAnimations || devTime >= 0 || !now.item) now.source = ""
        else { leave.target = now; leave.start() }
    }
    function _ready(sc) {
        sc.still = Qt.binding(function() { return player._still })
        sc.keyCounts = _counts
        sc.t = devTime >= 0 ? devTime : _still ? sc.stills[0] : 0
    }
    NumberAnimation {
        id: leave
        property: "opacity"; from: 1; to: 0; duration: Theme.motionBase; easing.type: Easing.OutCubic
        onFinished: target.source = ""
    }
    onDevTimeChanged: { if (devTime >= 0 && leave.running) leave.complete(); _restart() }
    function _restart() {
        if (_scene) _scene.t = devTime >= 0 ? devTime : _still ? _scene.stills[0] : 0
    }
    // The step before or after; from a paused scene, its still.
    function step(d) { if (_scene) goTo(_scene.step + d) }
    function goTo(i) {
        if (!_scene) return
        var n = Math.max(0, Math.min(2, i))
        _scene.t = paused || _still ? _scene.stills[n] : _scene.starts[n]
        stillTimer.restart()
    }

    readonly property int _radius: Math.round(18 * Theme.uiScale)        // as SettingsCardGlass
    readonly property int _side:   Math.round(24 * Theme.k)
    readonly property int _bandH:  Math.round(212 * Theme.k)

    GlassPanel { anchors.fill: parent; radius: player._radius; shadow: false }

    FrameAnimation {
        running: player.shown && player._scene !== null && !player.paused && !player._still
                 && player.Window.active && !WindowMove.moving
        // A long frame (the scene being built) must not jump the story ahead.
        onTriggered: {
            var sc = player._scene
            var t = sc.t + Math.min(frameTime, 0.1) * 1000
            if (t >= sc.loop) sc.opening = false
            sc.t = t % sc.loop
        }
    }
    Timer {
        id: stillTimer
        interval: 4000; repeat: true
        running: player.shown && player._scene !== null && Theme.reduceAnimations && !player.paused && player.devTime < 0
        onTriggered: player._scene.t = player._scene.stills[(player._scene.step + 1) % 3]
    }

    // ── The scene: all the width, never less than 16:9 ──
    Item {
        id: stage
        width: parent.width
        height: Math.max(0, Math.min(parent.height - player._bandH, Math.round(width * 9 / 16)))
        layer.enabled: true
        layer.effect: MultiEffect {
            autoPaddingEnabled: false
            maskEnabled: true
            maskSource: stageMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
        Loader {
            id: sceneA
            width: stage.width / Math.max(0.01, scale); height: 1080
            transformOrigin: Item.TopLeft
            scale: stage.height / 1080
            z: player._front === 0 ? 0 : 1        // the one leaving is over the one that stays
            onLoaded: player._ready(item)
        }
        Loader {
            id: sceneB
            width: stage.width / Math.max(0.01, scale); height: 1080
            transformOrigin: Item.TopLeft
            scale: stage.height / 1080
            z: player._front === 1 ? 0 : 1        // the one leaving is over the one that stays
            onLoaded: player._ready(item)
        }
        Rectangle {
            z: 2
            visible: player.paused
            anchors.centerIn: parent
            width: Math.round(96 * Theme.k); height: width; radius: width / 2
            color: "#d90f1519"; border.color: "#30ffffff"; border.width: 1
            Row {
                anchors.centerIn: parent
                spacing: Math.round(10 * Theme.k)
                Repeater {
                    model: 2
                    Rectangle { width: Math.round(10 * Theme.k); height: Math.round(34 * Theme.k); radius: 2; color: Theme.stageText }
                }
            }
        }
        MouseArea { z: 3; anchors.fill: parent; onClicked: player.paused = !player.paused }
    }
    // ⚠️ A pixel less than the card's radius: at the same one the card showed as a pale hair around
    // the scene's corners in Light.
    Item {
        id: stageMask
        width: stage.width; height: stage.height
        visible: false
        layer.enabled: true
        Rectangle {
            anchors.fill: parent
            topLeftRadius: player._radius - 1
            topRightRadius: player._radius - 1
        }
    }

    // ── The sequence ──
    Item {
        x: player._side
        y: stage.height
        width: player.width - 2 * player._side
        height: player._bandH

        Label {
            id: nameLabel
            y: Math.round(16 * Theme.k)
            height: Math.round(46 * Theme.k)
            verticalAlignment: Text.AlignVCenter
            text: player.lesson ? player.lesson.name : ""
            font.family: Theme.family; font.pixelSize: Theme.pxH2; font.weight: Font.DemiBold
            color: Theme.text
        }
        Column {
            anchors.left: nameLabel.right; anchors.leftMargin: Math.round(22 * Theme.k)
            anchors.right: goBtn.left; anchors.rightMargin: Math.round(20 * Theme.k)
            anchors.verticalCenter: nameLabel.verticalCenter
            spacing: Math.round(3 * Theme.k)
            Label {
                width: parent.width
                text: player.lesson ? player.lesson.lead : ""
                elide: Text.ElideRight
                font.family: Theme.family; font.pixelSize: Theme.pxSmall
                color: Theme.text2
            }
            Row {
                id: noteRow
                width: parent.width
                spacing: Math.round(8 * Theme.k)
                ActionHint {
                    id: noteGlyph
                    visible: player.lesson !== null && player.lesson.noteKey !== ""
                    buttonKey: player.lesson ? player.lesson.noteKey : ""
                    keyLabel: player.lesson && player.lesson.kbNoteKey ? player.lesson.kbNoteKey : ""
                    size: Math.round(20 * Theme.k)
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: noteRow.width - (noteGlyph.visible ? noteGlyph.width + noteRow.spacing : 0)
                    elide: Text.ElideRight
                    text: !player.lesson ? "" : player._kb && player.lesson.kbNote ? player.lesson.kbNote : player.lesson.note
                    font.family: Theme.family; font.pixelSize: Theme.pxSmall
                    color: Theme.text3
                }
            }
        }
        // For the mouse: with the pad and the keyboard A on the lesson does the same, so the D-pad
        // never leaves the list.
        DialogButton {
            id: goBtn
            anchors.right: parent.right
            anchors.verticalCenter: nameLabel.verticalCenter
            activeFocusOnTab: false
            focusPolicy: Qt.NoFocus
            text: player.lesson ? player.lesson.button : ""
            onActivated: player.go()
        }

        Row {
            id: stepsRow
            y: Math.round(76 * Theme.k)
            width: parent.width
            spacing: Math.round(12 * Theme.k)
            Repeater {
                model: player._steps
                delegate: Rectangle {
                    id: card
                    required property int index
                    required property var modelData
                    readonly property bool _cur: player._scene !== null && player._scene.step === index
                    readonly property int _pad: Math.round(16 * Theme.k)
                    width: (stepsRow.width - 2 * stepsRow.spacing) / 3
                    height: Math.round(116 * Theme.k)
                    radius: Math.round(12 * Theme.k)
                    color: _cur ? Qt.rgba(Theme.accentFill.r, Theme.accentFill.g, Theme.accentFill.b, 0.18)
                                : Qt.rgba(Theme.tintBase.r, Theme.tintBase.g, Theme.tintBase.b, 0.06)
                    border.width: _cur ? 0 : 1
                    border.color: Theme.line

                    Row {
                        id: head
                        x: card._pad; y: Math.round(13 * Theme.k)
                        height: Math.round(28 * Theme.k)
                        spacing: Math.round(9 * Theme.k)
                        Repeater {
                            model: card.modelData.keys
                            delegate: Item {
                                id: keyItem
                                required property int index
                                required property var modelData
                                readonly property bool _down: card._cur && player._scene.pressed(card.index, index)
                                width: keyGlyph.implicitWidth
                                height: head.height
                                ActionHint {
                                    id: keyGlyph
                                    anchors.centerIn: parent
                                    buttonKey: keyItem.modelData.pad
                                    keyLabel: keyItem.modelData.key
                                    size: Math.round(26 * Theme.k)
                                    opacity: card.modelData.off ? 0.4 : 1
                                    transform: Translate {
                                        readonly property bool _stick: keyItem.modelData.pad === "RSMOVE" && card._cur
                                        x: _stick ? player._scene.stickX * keyGlyph.size * 0.16 : 0
                                        y: _stick ? player._scene.stickY * keyGlyph.size * 0.16 : 0
                                    }
                                }
                                // Held down in the scene, this instant.
                                Rectangle {
                                    visible: keyItem._down
                                    anchors.centerIn: parent
                                    width: keyGlyph.width + Math.round(9 * Theme.k)
                                    height: keyGlyph.height + Math.round(9 * Theme.k)
                                    radius: keyItem.modelData.key !== "" || keyGlyph.width > keyGlyph.height ? Math.round(11 * Theme.k) : height / 2
                                    color: "transparent"
                                    border.width: Math.max(2, Math.round(3 * Theme.k))
                                    border.color: Theme.ink
                                }
                            }
                        }
                        Label {
                            leftPadding: card.modelData.keys.length > 0 ? Math.round(5 * Theme.k) : 0
                            width: Math.min(implicitWidth, card.width - 2 * card._pad - x)
                            height: parent.height
                            verticalAlignment: Text.AlignVCenter
                            text: card.modelData.title
                            elide: Text.ElideRight
                            font.family: Theme.family; font.pixelSize: Theme.pxBody; font.weight: Font.Medium
                            color: Theme.text
                        }
                    }
                    Label {
                        x: card._pad
                        y: Math.round(50 * Theme.k)
                        width: card.width - 2 * card._pad
                        height: progressBar.y - y - Math.round(2 * Theme.k)
                        text: card.modelData.desc
                        wrapMode: Text.WordWrap
                        elide: Text.ElideRight
                        font.family: Theme.family; font.pixelSize: Theme.pxSmall
                        color: Theme.text2
                    }
                    // How far the scene is through this step.
                    Rectangle {
                        id: progressBar
                        visible: card._cur && !Theme.reduceAnimations
                        x: card._pad
                        y: card.height - Math.round(9 * Theme.k)
                        height: Math.max(2, Math.round(3 * Theme.k))
                        radius: height / 2
                        width: card._cur ? (card.width - 2 * card._pad) * player._scene.progress : 0
                        color: Theme.ink
                    }
                    MouseArea { anchors.fill: parent; onClicked: player.goTo(card.index) }
                }
            }
        }
    }
}
