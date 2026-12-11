import Theme 1.0
import QtQuick 2.0
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3

NavigableDialog {
    id: dialog

    // ── Public API (preserved from legacy version) ────────────────────────────
    property string text: ""
    property alias  showSpinner: spinner.visible
    // (S53: helpText, helpTextSeparator and the Troubleshooting helpUrl went with their last
    // callers — no message offers Moonlight's Help since S20.)

    // ── New API ───────────────────────────────────────────────────────────────
    // The popup's title, above the body. Named `headerText` (not `header`) to avoid colliding
    // with Dialog's built-in `header: Item` slot. ⚠️ 26/11/2026 (plan §10.6, popup B): a real
    // title — large, in sentence case, in the middle — where it was a small uppercase eyebrow, the
    // smallest words of the popup; the body under it is the explanation.
    property string headerText: ""

    // A result line under the title (S12, 02/12/2026): a mark — "ok" (the green tick), "fail" (a
    // red ✗) or "" (none) — and its words, as the steps of Wake and PyroWave Test. The body below
    // it is then the one sentence on what to do.
    property string resultMark: ""
    property string resultText: ""

    // The focus on the last button — Cancel on a confirmation (G1 D9.2) — from the first frame.
    // ⚠️ S32 (04/12/2026, Marcello): it was set in onOpened, at the END of the entrance, so the
    // focus sat on the first button (Remove, Delete…) while the popup came in and was seen jumping
    // to Cancel. `visible` turns true before the entrance starts and before Qt gives the popup its
    // focus, which then goes to the button chosen here. Connections, not onVisibleChanged: an
    // instance's own handler would replace one written here. onOpened stays as the fallback.
    function _focusLastButton() {
        if (dialog.footer && dialog.footer.count > 0) {
            var b = dialog.footer.itemAt(dialog.footer.count - 1)
            if (b && !b.activeFocus) b.forceActiveFocus(Qt.TabFocus)
        }
    }
    Connections {
        target: dialog
        function onVisibleChanged() { if (dialog.visible) dialog._focusLastButton() }
    }
    onOpened: _focusLastButton()

    contentItem: ColumnLayout {
        spacing: dialog._px(12)

        Label {
            visible: dialog.headerText.length > 0
            text: dialog.headerText
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            Layout.maximumWidth: dialog._px(520)
            Layout.alignment: Qt.AlignHCenter
        }

        Spinner {
            id: spinner
            visible: false
            running: visible
            implicitWidth: dialog._px(56)
            implicitHeight: dialog._px(56)
            Layout.alignment: Qt.AlignHCenter
        }

        Row {
            visible: dialog.resultText.length > 0
            spacing: dialog._px(10)
            Layout.alignment: Qt.AlignHCenter
            Item {
                width: dialog._px(26); height: dialog._px(26)
                anchors.verticalCenter: parent.verticalCenter
                visible: dialog.resultMark !== ""
                SuccessTick {
                    anchors.centerIn: parent
                    size: dialog._px(18)
                    visible: dialog.resultMark === "ok"
                    onVisibleChanged: if (visible) play()
                }
                Label {
                    anchors.centerIn: parent
                    visible: dialog.resultMark === "fail"
                    text: "✗"
                    font.family: Theme.family
                    font.pixelSize: Theme.pxBody
                    color: Theme.danger
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                // Never wider than the body's column (S53: a controller's long name ran out of
                // the dialog); a long result wraps instead.
                width: Math.min(implicitWidth, dialog._px(520) - dialog._px(36))
                wrapMode: Text.Wrap
                text: dialog.resultText
                textFormat: Text.PlainText
                font.family: Theme.family
                font.pixelSize: Theme.pxTitle
                // A failure in red, as inside Add a host and Pair (S20, 03/12/2026).
                color: dialog.resultMark === "fail" ? Theme.danger : Theme.text
            }
        }

        Label {
            id: bodyLabel
            // Not drawn when empty: a dialog whose title and verb say it all has no sentence (S53).
            visible: dialog.text.length > 0
            text: dialog.text
            font.family: Theme.family
            font.pixelSize: dialog.headerText.length > 0 ? Theme.pxBody : Theme.pxTitle
            color: dialog.headerText.length > 0 ? Theme.text2 : Theme.text
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: dialog._px(520)
        }
    }
}
