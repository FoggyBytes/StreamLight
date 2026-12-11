import QtQuick 2.0
import QtQuick.Controls 2.2

import Theme 1.0

import ComputerManager 1.0

// `StreamLight stream <host> <app>` until the curtain takes over (S53, 09/12/2026): on the app's
// floor in the app's sizes, its error titled, its quit dialog the host page's (S24).
Item {
    function onSearchingComputer() {
        stageLabel.text = qsTr("Connecting to the host…")
    }

    function onSearchingApp() {
        stageLabel.text = qsTr("Loading the app list…")
    }

    function onSessionCreated(appName, session, boxArt, isResume) {
        var component = Qt.createComponent("StreamSegue.qml")
        var segue = component.createObject(stackView, {
            "appName": appName,
            "session": session,
            // The cover and its blurred background, as a launch from the host page has them.
            "boxArt": boxArt,
            "isResume": isResume,
            "quitAfter": true
        })
        stackView.push(segue)
    }

    function onLaunchFailed(message) {
        errorDialog.resultText = message
        errorDialog.open()
        console.error(message)
    }

    function onAppQuitRequired(appName) {
        quitAppDialog.appName = appName
        quitAppDialog.open()
    }

    // For the capture tool only (S53, AppShell.devGlobal): the waiting line, with no launcher.
    property string devText: ""

    StackView.onActivated: {
        if (devText !== "") { stageLabel.text = devText; return }
        if (!launcher.isExecuted()) {
            // (toolbar removed in 3.0 redesign)

            launcher.searchingComputer.connect(onSearchingComputer)
            launcher.searchingApp.connect(onSearchingApp)
            launcher.sessionCreated.connect(onSessionCreated)
            launcher.failed.connect(onLaunchFailed)
            launcher.appQuitRequired.connect(onAppQuitRequired)
            launcher.execute(ComputerManager)
        }
    }

    NebbiaBackground { anchors.fill: parent }

    Row {
        anchors.centerIn: parent
        spacing: Math.round(stageLabel.font.pixelSize * 0.45)

        Spinner {
            id: stageSpinner
            bodySize: stageLabel.font.pixelSize
            running: visible
        }

        Label {
            id: stageLabel
            height: stageSpinner.height
            font.family: Theme.family
            font.pixelSize: Theme.pxTitle
            color: Theme.stageText
            verticalAlignment: Text.AlignVCenter
        }
    }

    ErrorMessageDialog {
        id: errorDialog
        headerText: qsTr("Couldn't start the stream")

        onClosed: {
            Qt.quit();
        }
    }

    // As the host page's (S24): the title the action and its object.
    NavigableMessageDialog {
        id: quitAppDialog
        text: qsTr("Unsaved progress will be lost")
        standardButtons: Dialog.Ok | Dialog.Cancel
        headerText: qsTr("Quit %1").arg(String(appName).replace(/</g, "‹"))
        acceptText: qsTr("Quit")
        affirmativeIsDanger: true
        property string appName : ""

        function quitApp() {
            var component = Qt.createComponent("QuitSegue.qml")
            var params = {"appName": appName, "quitRunningAppFn": function() { launcher.quitRunningApp() }}
            stackView.push(component.createObject(stackView, params))
        }

        onAccepted: quitApp()
        onRejected: Qt.quit()
    }
}
