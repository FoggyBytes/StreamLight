import QtQuick 2.0
import QtQuick.Controls 2.2

// The app's error (S20, Marcello 03/12/2026): the title says what did not work (G7 D3 — never
// «Error» alone), then ✗ and what happened in red (`resultText`), then what to do in grey (`text`),
// a code in small under it when there is one (G7 D8). One button, Close, with the focus. Help —
// Moonlight's guide in the browser — is gone: it spoke of neither StreamLight nor StreamTweak.
//
// A caller that still sets only `text` gets the sentence alone under the title; the series moves
// each one to the three parts in its own section.
NavigableMessageDialog {
    headerText: qsTr("Something went wrong")
    standardButtons: Dialog.Ok
    resultMark: resultText.length > 0 ? "fail" : ""
}
