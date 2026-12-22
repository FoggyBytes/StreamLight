import QtQuick

import Theme 1.0

// The shared clipboard. Facts: ClipboardSync (only while streaming, text up to 32 KB, both ways; text
// with a password manager's marker is cleared when the origin is emptied, after 60 s, and at the end of
// the stream), off by default (clipboardSync).
GuideScene {
    id: sc

    stills: [3300, 7900, 11600]
    readonly property real go: step === 0 ? ramp(1700, 2500) : step === 1 ? ramp(6200, 7000) : ramp(10100, 10900)
    readonly property bool sent: step === 0 ? t > 1000 : step === 1 ? t > 5500 : t > 9600
    readonly property bool landed: step === 0 ? t > 2900 : step === 1 ? t > 7400 : false
    readonly property bool cleared: t > 12300
    readonly property bool waiting: step === 2 && t > 10900 && !cleared
    readonly property string words: step === 0 ? "See you at nine" : step === 1 ? "Level code: 7RAIL" : "••••••••••"
    // The second step starts on the host and comes this way.
    readonly property bool back: step === 1

    // A desktop with a note open on it; `origin` is the side the text is copied on.
    component Note: Item {
        id: face
        property bool origin: false
        GuideKit.Desktop {}
        Rectangle {
            anchors.centerIn: parent; anchors.verticalCenterOffset: -40; width: 1400; height: 640; radius: 28; color: "#f3f5f8"
            Rectangle { width: parent.width; height: 104; radius: 28; color: "#e1e7ec" }
            Rectangle { x: 84; y: 196; width: made.width + 40; height: 120; color: "#a9d4f5"; visible: face.origin && sc.sent && sc.step < 2 }
            GuideKit.Txt {
                id: made
                x: 104; y: 206; color: "#1b1f24"; font.pixelSize: 80
                text: face.origin ? (sc.step === 2 ? "Password manager" : sc.words) : sc.landed ? sc.words : ""
            }
            GuideKit.Txt { x: 104; y: 206; color: "#5b646d"; font.pixelSize: 74; visible: sc.step === 2 && !face.origin && sc.t > 10900
                           text: sc.cleared ? "Nothing to paste" : "Ready to paste" }
            Row {
                anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 56; spacing: 24
                visible: face.origin ? sc.sent && !sc.landed && sc.go < 1 : sc.landed
                Repeater {
                    model: ["Ctrl", face.origin ? "C" : "V"]
                    Rectangle {
                        width: kt.width + 64; height: 112; radius: 22; color: "#22303a"
                        GuideKit.Txt { id: kt; anchors.centerIn: parent; text: modelData; font.pixelSize: 60 }
                    }
                }
            }
        }
    }

    GuideKit.Floor {}
    GuideDuo {
        id: duo
        anchors.fill: parent
        front: sc.swap(1, [[1700, 0], [6200, 1], [10100, 0]])       // the text and the eye go together
        hostName: "Host, in the stream"
        hostFace: Component { Note { origin: sc.back } }
        hereFace: Component { Note { origin: !sc.back } }
    }
    GuideKit.Panel {        // what travels, then how long it stays
        visible: sc.sent && sc.go > 0 && sc.go < 1 || sc.waiting
        readonly property real p: sc.back ? sc.go : 1 - sc.go
        readonly property real host: duo.hostBox.x + duo.hostBox.width / 2
        readonly property real here: duo.hereBox.x + duo.hereBox.width / 2
        x: sc.mix(host, here, p) - width / 2
        y: 508 + (sc.waiting ? 40 : -60); width: trav.width + 80; height: 112; radius: 26
        color: "#0f3942"; border.color: Theme.darkAccent; border.width: 4
        GuideKit.Txt { id: trav; anchors.centerIn: parent; font.pixelSize: 46
                       text: sc.waiting ? "Cleared in " + Math.max(0, Math.round(60 * (1 - sc.linear(10900, 12300)))) + " s" : sc.words }
    }
}
