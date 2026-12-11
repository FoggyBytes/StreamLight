import QtQuick
import QtQuick.Effects

import Theme 1.0

/*
 * ── The PIN pad's background (9.0.0, plan phase 7, variant A of TendeVetroMockup.qml) ───────
 *
 * The host's own picture — the one Home shows for it, when Home shows pictures — blurred and
 * darkened, as the Windows logon screen blurs its own; the app's floor and its waves when there is
 * none. StreamSegue draws it under UnlockPad. `showingPicture` tells the pad which glass to be
 * (§9.6 rule 1).
 */
Item {
    id: pb

    // A local path, or "" for Nebbia.
    property string picture: ""
    readonly property bool showingPicture: pic.status === Image.Ready && picture !== ""

    // The app's floor and its waves, as under the PIN pad of 8.8.4 (25/11/2026); the pad reads
    // `showingPicture`.
    AmbientBackground {}

    Image {
        id: pic
        anchors.fill: parent
        visible: false
        source: pb.picture !== "" ? "file:///" + pb.picture : ""
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        sourceSize.width: 1920
    }
    MultiEffect {
        anchors.fill: parent
        source: pic
        visible: pb.showingPicture
        autoPaddingEnabled: false
        blurEnabled: true; blur: 1.0; blurMax: 48; blurMultiplier: 0.5
    }
    Rectangle {
        anchors.fill: parent
        visible: pb.showingPicture
        color: "#000000"
        opacity: 0.35
    }
}
