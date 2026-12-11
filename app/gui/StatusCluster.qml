import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Effects
import QtQuick.Window 2.15

import Theme 1.0
import PowerStatus 1.0
import StreamingPreferences 1.0
import SdlGamepadKeyNavigation 1.0

/*
 * Time, date and — on a device that has one — the battery, for the top-right of the window; and
 * since 8.7.0, on their left, the charge of the pads connected without a cable.
 *
 * ⚠️ Instantiated once, by AppShell, and never by a page. Every page it appears on had its own
 * copy anchored to its own header, and the three headers do not agree on where their corner is,
 * so the clock moved on every page change. The positioning note is on the AppShell instance.
 *
 * 8.7.0 (variant C of docs/mockups/pad-batteria, Marcello, 11/11/2026): one block on the right —
 * the time, the date under it, the device's battery under that — right-aligned and centred on the
 * pads at its left, with a thin divider between. Each pad is its maker's logo (Xbox, PlayStation,
 * Nintendo, Steam; any other a plain pad outline) over a four-cell gauge. Levels
 * and no figure: a pad on the Xbox Wireless Adapter only knows four, so a percentage would be a
 * precision it does not have. The device's own battery keeps its percentage — Windows' is exact.
 * Until 8.6.x the date and the battery shared the second line; the pads' column needed the block
 * on the right to be one piece it could centre on.
 *
 * Sizes are fixed pixels rather than the `_u` scale the cards use: this has to sit against the
 * wordmark opposite, not against the stage below it.
 *
 * ⚠️ Deliberately not shared with UnlockPad, which also draws a time and a date. That one is
 * imitating the Windows logon screen — big, light, centred — because looking like Windows is
 * how it says whose password you are typing. Same two values, opposite jobs.
 */
Row {
    id: root

    spacing: 18

    // Only the minute is on screen, so a change of minute is the only thing worth repainting
    // for. Ticking every second and comparing is what survives the machine being suspended:
    // a timer armed for the next minute boundary comes back from sleep pointing at the past.
    property date _now: new Date()

    /*
     * 9.0.0: standing straight on Home's background (Nebbia or a picture) — light words with a
     * soft shadow in both themes, like everything else there (§9.6 rules 2 and 5). Set by
     * AppShell while Home is on screen.
     */
    property bool onStage: false
    readonly property color _t1: onStage ? Theme.stageText  : Theme.text
    readonly property color _t3: onStage ? Theme.stageText2 : Theme.text3
    /*
     * ⚠️ AppShell draws this through `scale: Theme.uiScale`, and a layer or an effect is
     * rasterised at the item's own size — then stretched by that scale (25/11/2026, Marcello: the
     * pad's logo and its gauge «pixellati» on a 4K screen). Every texture here is made this many
     * times larger than the item, so it is drawn at the screen's real resolution.
     */
    readonly property real _k: Math.max(1, Theme.uiScale) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1)
    // ⚠️ No shadow layer since 28/11/2026 (Marcello's capture of the host page): its 2 px offset,
    // stretched by AppShell's scale, read as a second, blurred clock under the first. Where this
    // stands on a picture (host page, game page) the top of the page already has a dark veil.

    // Charging is the one state worth colouring for its own sake — it is the answer to "can I
    // unplug and go". Below that the colours are the app's own semantics: amber is a warning,
    // red is a problem. A healthy battery takes the time's own colour — black in Light, white in
    // Dark (25/11/2026, Marcello: the date's grey read «sbiadito»).
    // In the clock's colour while charging too (03/12/2026, Marcello): the bolt says it; only a low
    // battery keeps its warning colours.
    readonly property color _batteryColor: PowerStatus.charging ? root._t1
                                         : PowerStatus.percent <= 10 ? Theme.danger
                                         : PowerStatus.percent <= 20 ? Theme.warning
                                         : root._t1

    // The pads' charge (SdlGamepadKeyNavigation.padBatteries): only pads without a cable, only
    // while the interface has them open — so nothing during a stream, when this is not on screen.
    readonly property var _pads: SdlGamepadKeyNavigation.padBatteries
    readonly property bool _hasPads: _pads.length > 0

    // The block on the right has more empty room above the time's figures than under the last
    // line's, so its geometric centre reads high: the pads and the divider sit 2 px lower.
    readonly property int _opticalOffset: 2

    Timer {
        interval: 1000
        running: true
        repeat: true
        onTriggered: {
            var d = new Date()
            if (d.getMinutes() !== root._now.getMinutes() || d.getDate() !== root._now.getDate()) {
                root._now = d
            }
        }
    }

    function _padColor(pad) {
        if (pad.charging) return Theme.online
        if (pad.critical) return Theme.danger
        if (pad.level === 1) return Theme.warning
        return root._t1
    }
    function _logo(brand) {
        // White, or the _dark copy (#111a1f, the app's other dark icons) in Light off a picture —
        // drawn as they are, no effect to colour them (25/11/2026: the colorizing layer, under the
        // scale AppShell draws this through, stayed a touch soft).
        var d = Theme.light && !root.onStage ? "_dark" : ""
        switch (brand) {
        case "xbox":  return "qrc:/res/store_xbox" + d + ".svg"
        case "ps":    return "qrc:/res/pad_logo_ps" + d + ".svg"
        case "steam": return "qrc:/res/store_steam" + d + ".svg"
        case "switch": return "qrc:/res/pad_logo_switch" + d + ".svg"
        default:      return "qrc:/res/pad_logo_generic" + d + ".svg"
        }
    }

    // The charging bolt, shared by the device's battery and the pads': outboard of the gauge
    // rather than over it — laid on top it would be invisible against the fill at high charge and
    // against nothing at low charge, and a knockout needs a flat background this page does not have.
    component Bolt: Canvas {
        id: bolt
        property color tint: Theme.online
        width: 7
        height: 11
        onTintChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = tint
            ctx.beginPath()
            ctx.moveTo(width * 0.78, 0)
            ctx.lineTo(width * 0.10, height * 0.54)
            ctx.lineTo(width * 0.46, height * 0.54)
            ctx.lineTo(width * 0.22, height)
            ctx.lineTo(width * 0.90, height * 0.44)
            ctx.lineTo(width * 0.54, height * 0.44)
            ctx.closePath()
            ctx.fill()
        }
    }

    // ── The pads ─────────────────────────────────────────────────────────────
    Row {
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: root._opticalOffset
        spacing: 18
        visible: root._hasPads

        Repeater {
            model: root._pads

            delegate: Column {
                id: pad
                required property var modelData
                readonly property color tint: root._padColor(modelData)

                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                spacing: 7

                // The maker's logo, black in Light and white in Dark (25/11/2026): only the charge
                // takes a colour. A white SVG or its _dark copy (_logo), rasterised at twice the
                // screen's real size and drawn as it is.
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 20
                    height: 20
                    source: root._logo(pad.modelData.brand)
                    sourceSize: Qt.size(Math.ceil(width * root._k * 2), Math.ceil(height * root._k * 2))
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                }

                // Under it: the four cells, the body centred on the logo — the terminal sits
                // outside the centring, and so does the bolt while it charges (it used to be in
                // the same row and pushed the gauge off centre).
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 22
                    height: 13

                    Bolt {
                        anchors.right: cellsBody.left
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        visible: pad.modelData.charging
                        tint: pad.tint
                    }

                    Rectangle {
                        id: cellsBody
                        anchors.fill: parent
                        radius: 3.5
                        color: "transparent"
                        border.width: 1.3
                        border.color: Qt.rgba(pad.tint.r, pad.tint.g, pad.tint.b, 0.6)
                    }

                    Rectangle {
                        anchors.left: cellsBody.right
                        anchors.leftMargin: 0.6
                        anchors.verticalCenter: parent.verticalCenter
                        width: 2.1
                        height: 5.2
                        radius: 1.05
                        color: cellsBody.border.color
                    }

                    Row {
                        anchors.left: cellsBody.left
                        anchors.leftMargin: 2.6
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1.2

                        Repeater {
                            model: 4
                            delegate: Rectangle {
                                required property int index
                                width: (22 - 5.2 - 3 * 1.2) / 4
                                height: 13 - 5.2
                                radius: 0.8
                                color: index < pad.modelData.level
                                       ? pad.tint
                                       : Qt.rgba(pad.tint.r, pad.tint.g, pad.tint.b, 0.16)
                            }
                        }
                    }
                }
            }
        }
    }

    // Between the pads and the time: as tall as the block on the right, a little short of it.
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: root._opticalOffset
        visible: root._hasPads
        width: 1
        height: clockBlock.height - 10
        color: Qt.rgba(root._t3.r, root._t3.g, root._t3.b, 0.4)
    }

    // ── Time, date, the device's battery ─────────────────────────────────────
    Column {
        id: clockBlock
        anchors.verticalCenter: parent.verticalCenter
        spacing: 3

        Label {
            anchors.right: parent.right
            // "AP" is Qt's uppercase AM/PM, and the hour loses its leading zero with it — the two
            // go together, nobody writes "04:07 PM".
            text: Qt.formatTime(root._now,
                                StreamingPreferences.clockFormat === StreamingPreferences.CF_12H
                                ? "h:mm AP" : "HH:mm")
            font.family: Theme.family
            font.pixelSize: Theme.fontH1
            font.weight: Font.Medium
            color: root._t1
        }

        Label {
            anchors.right: parent.right
            // All three patterns are numeric, so no locale comes into it: what the setting picks
            // is the order of the fields, which is the only thing people disagree about.
            text: {
                switch (StreamingPreferences.dateFormat) {
                case StreamingPreferences.DF_MDY: return Qt.formatDate(root._now, "MM/dd/yyyy")
                case StreamingPreferences.DF_YMD: return Qt.formatDate(root._now, "yyyy/MM/dd")
                default:                          return Qt.formatDate(root._now, "dd/MM/yyyy")
                }
            }
            font.family: Theme.family
            font.pixelSize: Theme.fontSmall
            // The clock's colour (03/12/2026, Marcello): it was the third grey.
            color: root._t1
        }

        // Absent entirely on a desktop: an empty gauge or a "no battery" note would both be
        // saying something about a thing this machine does not have.
        Row {
            anchors.right: parent.right
            spacing: 6
            visible: PowerStatus.present

            Bolt {
                anchors.verticalCenter: parent.verticalCenter
                visible: PowerStatus.charging
                tint: root._batteryColor
            }

            // The gauge: body, terminal, and a fill that is the actual charge.
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: 26
                height: 13

                Rectangle {
                    id: batteryBody
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: 22
                    height: parent.height
                    radius: 3.5
                    color: "transparent"
                    border.width: 1.3
                    // The outline is the container, not the reading — kept dimmer than the fill
                    // so a nearly-empty battery looks empty instead of looking like an outline.
                    border.color: Qt.rgba(root._batteryColor.r, root._batteryColor.g,
                                          root._batteryColor.b, 0.6)
                }

                Rectangle {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 2.1
                    height: 5.2
                    radius: 1.05
                    color: batteryBody.border.color
                }

                Rectangle {
                    anchors.left: batteryBody.left
                    anchors.leftMargin: 2.6
                    anchors.verticalCenter: parent.verticalCenter
                    height: batteryBody.height - 5.2
                    // A floor of 2px: at 1% a proportional bar would round away to nothing and
                    // the gauge would read as "no data" at exactly the moment it matters most.
                    width: Math.max(2, (batteryBody.width - 5.2) *
                                       Math.max(0, Math.min(100, PowerStatus.percent)) / 100)
                    radius: 1.3
                    color: root._batteryColor

                    Behavior on width {
                        enabled: !Theme.reduceAnimations
                        NumberAnimation { duration: Theme.motionBase; easing.type: Easing.OutCubic }
                    }
                }
            }

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: PowerStatus.percent + "%"
                font.family: Theme.family
                font.pixelSize: Theme.fontSmall
                font.weight: Font.Medium
                color: root._batteryColor
            }
        }
    }
}
