import QtQuick 2.0
import QtQuick.Controls 2.2

import Theme 1.0

import ComputerManager 1.0
import Session 1.0

Item {
    function onSearchingComputer() {
        stageLabel.text = qsTr("Connecting to the host…")
    }

    function onQuittingApp() {
        stageLabel.text = qsTr("Quitting the app…")
    }

    function onFailure(message) {
        errorDialog.resultText = message
        errorDialog.open()
    }

    // For the capture tool only (S53, AppShell.devGlobal): the waiting line, with no launcher.
    property string devText: ""

    StackView.onActivated: {
        if (devText !== "") { stageLabel.text = devText; return }
        if (!launcher.isExecuted()) {
            // (toolbar removed in 3.0 redesign)
            launcher.searchingComputer.connect(onSearchingComputer)
            launcher.quittingApp.connect(onQuittingApp)
            launcher.failed.connect(onFailure)
            launcher.execute(ComputerManager)
        }
    }

    // 9.0.0 (plan phase 7): the app's floor, Nebbia, with light words — no game to show here.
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
            // (S53: a `text: stageText` here bound to a name that never existed.)
            font.family: Theme.family
            font.pixelSize: Theme.pxTitle
            color: Theme.stageText
            verticalAlignment: Text.AlignVCenter
        }
    }

    ErrorMessageDialog {
        id: errorDialog
        headerText: qsTr("Couldn't quit the game")

        onClosed: {
            Qt.quit()
        }
    }
}
