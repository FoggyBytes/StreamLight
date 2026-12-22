import QtQuick

import Theme 1.0

// The Guide's Link matching: the same stream without StreamTweak and with it. A fast host sends each
// frame as a burst, the slower link cannot drain it and now and then packets are lost, the sound's first; before
// the launch StreamLight asks for this device's speed; then the two run evenly. Facts: §38.
GuideScene {
    id: sc

    loop: 15000
    cuts: [5000, 9200]
    starts: [360, 5000, 9200]
    stills: [1600, 6100, 11600]

    readonly property color cText: "#f3f7f8"
    readonly property color cText2: "#a2b2ba"
    readonly property color cLine: "#30ffffff"
    readonly property color accent: Theme.darkAccent
    readonly property color good: "#4ade80"
    readonly property color warn: "#f5a623"
    readonly property color bad: "#f87171"

    readonly property real tt: t - (step === 0 ? 0 : cuts[step - 1])      // ms inside the step
    function within(x, y) { return Math.max(0, Math.min(1, (tt - x) / (y - x))) }
    readonly property real ask: step === 1 ? within(700, 1700) : 0
    readonly property bool changing: step === 1 && tt > 1700 && tt < 3300
    readonly property bool matched: step === 2 || (step === 1 && tt >= 3300)

    Rectangle { anchors.fill: parent; gradient: Gradient { GradientStop { position: 0; color: "#0b1216" } GradientStop { position: 1; color: "#12262d" } } }

    // The picture, 1920 wide, in the middle of whatever width the scene has.
    Item {
        width: 1920; height: 1080
        x: (sc.width - width) / 2

        component Label: Text { color: sc.cText; font.family: Theme.family; font.pixelSize: 34; font.weight: Font.Medium }
        component Box: Rectangle {
            property string name: ""
            property string sub: ""
            property color subTone: sc.cText
            width: 380; height: 300; y: 300; radius: 24; color: "#1a242a"; border.color: sc.cLine; border.width: 2
            Label { anchors.horizontalCenter: parent.horizontalCenter; y: 40; text: parent.name; font.pixelSize: 38; font.weight: Font.DemiBold }
            Label { anchors.horizontalCenter: parent.horizontalCenter; y: 178; text: parent.sub; font.pixelSize: 54; font.weight: Font.DemiBold; color: parent.subTone }
            Label { anchors.horizontalCenter: parent.horizontalCenter; y: 100; text: "wired link"; font.pixelSize: 28; color: sc.cText2 }
        }
        // the cable
        Rectangle { x: 480; y: 446; width: 960; height: 8; radius: 4; color: "#24ffffff" }
        Box { x: 100; name: "Host"; sub: sc.changing ? "Changing…" : sc.matched ? "1 Gbps" : "2.5 Gbps"; subTone: sc.changing ? sc.warn : sc.matched ? sc.good : sc.cText }
        Box { x: 1440; name: "This device"; sub: "1 Gbps"; subTone: sc.matched ? sc.good : sc.cText }
        Rectangle {
            x: 850; y: 350; width: 220; height: 200; radius: 20; color: "#1a242a"; border.color: sc.cLine; border.width: 2
            Label { anchors.horizontalCenter: parent.horizontalCenter; y: 20; text: "Switch"; font.pixelSize: 32 }
        }

        // ---- the packets: three frames of ten in the air, the last two of each carry the sound -------------------------------
        Repeater {
            model: sc.step === 1 ? 0 : 30
            Rectangle {
                readonly property int i: index % 10
                readonly property real local: (sc.tt - Math.floor(index / 10) * 800 + 24000) % 2400
                // Two of the ten carry the sound. One burst in three overflows: a loss now and then, as
                // measured, not at every frame.
                readonly property bool sound: i === 5 || i === 9
                readonly property bool lost: sc.step === 0 && sound && Math.floor(index / 10) === 1
                readonly property real out: i * (sc.step === 0 ? 20 : 62)             // a burst, or evenly
                readonly property real inSwitch: out + 330
                readonly property real leave: sc.step === 0 ? Math.max(inSwitch, 330 + i * 62) : inSwitch
                readonly property real p1: (local - out) / 330
                readonly property real p2: (local - leave) / 330
                readonly property real fall: (local - inSwitch) / 620
                readonly property bool started: sc.tt >= Math.floor(index / 10) * 800
                visible: started && p1 > 0 && (lost ? fall < 1 : p2 < 1)
                width: p1 >= 1 && p2 < 0 && !lost ? 15 : 22; height: 34; radius: 6
                color: lost && fall > 0 ? sc.bad : sound ? sc.accent : "#dfe8ec"
                x: p1 < 1 ? 480 + p1 * 420 : lost ? 915 + (i - 5) * 15 + fall * 20 : p2 < 0 ? 872 + i * 21 : 1030 + p2 * 400
                y: (lost && fall > 0 ? 433 + fall * fall * 300 : p1 >= 1 && p2 < 0 ? 470 : 433)
                opacity: lost && fall > 0.5 ? 2 * (1 - fall) : 1
            }
        }
        Label { visible: sc.step === 0; x: 960 - width / 2; y: 770; text: "Lost: the sound’s packets"; color: sc.bad; opacity: sc.within(1300, 1500) }

        // ---- what StreamLight asks for ----------------------------------------------------------------------------------------
        Rectangle {
            visible: sc.step === 1 && sc.ask > 0 && sc.ask < 1
            width: askT.implicitWidth + 56; height: 72; radius: 20; color: "#0f3942"; border.color: sc.accent; border.width: 2
            x: 1440 - width - (960 - width) * sc.ask; y: 230
            Label { id: askT; anchors.centerIn: parent; text: "1 Gbps, please" }
        }
        Label { visible: sc.step === 1; x: 960 - width / 2; y: 640; color: sc.cText2; text: sc.matched ? "Now the stream starts" : "Before the stream starts" }

        // ---- what you hear --------------------------------------------------------------------------------------------------
        Label { x: 100; y: 868; text: "What you hear"; font.pixelSize: 30; color: sc.cText2 }
        Repeater {
            model: 78
            Rectangle {
                readonly property real ph: index - sc.tt / 40
                readonly property bool gap: sc.step === 0 && sc.tt > 1300 && ((ph % 30) + 30) % 30 < 5
                readonly property real h: sc.step === 1 ? 6 : gap ? 6 : 24 + 84 * Math.abs(Math.sin(ph * 0.55) * Math.cos(ph * 0.21 + 1))
                x: 390 + index * 18.4; y: 888 - h / 2; width: 9; height: h; radius: 4.5
                color: sc.step === 1 ? "#40ffffff" : gap ? sc.bad : sc.accent
            }
        }
    }
}
