import QtQuick 2.0
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3

import Theme 1.0

import ComputerManager 1.0

// `StreamLight pair <host>` (S53, 09/12/2026): on the app's floor, the PIN shown as the Pair popup
// shows it (S16), the end as the app's dialogs say it — "Paired with FOGGY", "Couldn't pair with
// FOGGY". It was a line of 20-point text on the bare window ("Pairing... Please enter '1234' on
// FOGGY.") and an untitled error.
Item {
    property string _pcName: ""
    property string _pin: ""

    function onSearchingComputer() {
        stageLabel.text = qsTr("Connecting to the host…")
    }

    function onPairing(pcName, pin) {
        _pcName = pcName
        _pin = pin
        stageLabel.text = qsTr("Waiting for %1…").arg(pcName)
    }

    function onFailed(message) {
        stageRow.visible = false
        errorDialog.headerText = _pcName.length > 0 ? qsTr("Couldn't pair with %1").arg(_pcName)
                                                    : qsTr("Couldn't pair")
        errorDialog.resultText = message
        errorDialog.open()
    }

    function onSuccess(appName) {
        stageRow.visible = false
        pairCompleteDialog.headerText = _pcName.length > 0 ? qsTr("Paired with %1").arg(_pcName) : qsTr("Paired")
        pairCompleteDialog.open()
    }

    // Allow user to back out of pairing
    Keys.onEscapePressed: {
        Qt.quit()
    }
    Keys.onBackPressed: {
        Qt.quit()
    }
    Keys.onCancelPressed: {
        Qt.quit()
    }

    // For the capture tool only (S53, AppShell.devGlobal): the waiting line, with no launcher.
    property string devText: ""

    StackView.onActivated: {
        if (devText !== "") { _pcName = "FOGGY"; _pin = "1234"; stageLabel.text = devText; return }
        if (!launcher.isExecuted()) {
            // (toolbar removed in 3.0 redesign)

            launcher.searchingComputer.connect(onSearchingComputer)
            launcher.pairing.connect(onPairing)
            launcher.failed.connect(onFailed)
            launcher.success.connect(onSuccess)
            launcher.execute(ComputerManager)
        }
    }

    NebbiaBackground { anchors.fill: parent }

    ColumnLayout {
        anchors.centerIn: parent
        spacing: Math.round(18 * Theme.uiScale)

        // The PIN, once the host is found — the words and the box of the Pair popup.
        Label {
            visible: _pin.length > 0
            textFormat: Text.PlainText
            text: qsTr("Pair with %1").arg(_pcName)
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.stageText
            Layout.alignment: Qt.AlignHCenter
        }
        Label {
            visible: _pin.length > 0
            text: qsTr("Enter this PIN in the host's streaming server")
            font.family: Theme.family
            font.pixelSize: Theme.pxBody
            color: Theme.stageText2
            Layout.alignment: Qt.AlignHCenter
        }
        Rectangle {
            visible: _pin.length > 0
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Math.round(4 * Theme.uiScale)
            implicitWidth:  pinText.implicitWidth  + Math.round(64 * Theme.uiScale)
            implicitHeight: pinText.implicitHeight + Math.round(28 * Theme.uiScale)
            color: Qt.rgba(Theme.darkAccent.r, Theme.darkAccent.g, Theme.darkAccent.b, 0.08)
            border.color: Theme.darkAccent
            border.width: 2
            radius: Math.round(12 * Theme.uiScale)

            Label {
                id: pinText
                anchors.centerIn: parent
                text: _pin
                font.family: Theme.monoFamily
                font.pixelSize: Math.round(64 * Theme.uiScale * Theme.fontScale)
                font.weight: Font.DemiBold
                font.letterSpacing: 10 * Theme.uiScale
                color: Theme.darkAccent
            }
        }

        Row {
            id: stageRow
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: _pin.length > 0 ? Math.round(6 * Theme.uiScale) : 0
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
                font.pixelSize: _pin.length > 0 ? Theme.pxSmall : Theme.pxTitle
                color: _pin.length > 0 ? Theme.stageText2 : Theme.stageText
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    ErrorMessageDialog {
        id: errorDialog

        onClosed: {
            Qt.quit();
        }
    }

    NavigableMessageDialog {
        id: pairCompleteDialog
        closePolicy: Popup.CloseOnEscape

        standardButtons: Dialog.Ok
        onClosed: {
            Qt.quit()
        }
    }
}
