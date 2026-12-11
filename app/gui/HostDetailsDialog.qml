import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Theme 1.0

/*
 * ── Host details (9.0.0, 25/11/2026) ─────────────────────────────────────────────────────────
 *
 * Options → Details. It was a NavigableMessageDialog with the host's details as one centred block
 * of «Label: value» lines, the OK button a few pixels from the slab's edge (Marcello: «svecchiare
 * host details, rendere le voci più leggibili»). Now: the host's name as the title, the details
 * in two columns — what it is on the left in the secondary colour, the value on the right — one
 * per row with the dividers of Settings between them, and «—» for an address the host never had
 * (ComputerModel writes "<NULL>"). The text still comes whole from ComputerModel's DetailsRole;
 * this only reads it, so the C++ and its words do not move.
 */
NavigableDialog {
    id: dlg

    // ComputerModel's details, one «Label: value» per line.
    property string details: ""

    // S8 (Marcello, 01/12/2026): the technical rows go (UUID, Running Game ID, HTTPS Port), the
    // manual address only when there is one, and the words in sentence case (G7). The keys are
    // ComputerModel's, matched here so the C++ and its text do not move.
    readonly property var _keep: ({
        "Status":          qsTr("Status"),
        "Active Address":  qsTr("Address in use"),
        "Local Address":   qsTr("Local address"),
        "Remote Address":  qsTr("Remote address"),
        "IPv6 Address":    qsTr("IPv6 address"),
        "Manual Address":  qsTr("Manual address"),
        "MAC Address":     qsTr("MAC address"),
        "Also wakes with": qsTr("Also wakes with"),
        "Pair State":      qsTr("Pairing")
    })
    readonly property var _rows: {
        var out = []
        var lines = details.split("\n")
        for (var i = 0; i < lines.length; i++) {
            var line = lines[i]
            var at = line.indexOf(": ")
            if (at < 0) continue
            var v = line.substring(at + 2).trim()
            if (v === "" || v.indexOf("<NULL>") === 0) v = "—"
            out.push({ k: line.substring(0, at), v: v })
        }
        return out
    }
    // The first row is the name: it goes in the title.
    readonly property string _name: _rows.length > 0 ? _rows[0].v : ""
    // In pairs, two to a row; the IPv6 address — the one value too long for half the width —
    // goes last and takes the whole row. `top` = first row, no hairline above it.
    readonly property var _list: {
        var out = [], wide = []
        for (var i = 1; i < _rows.length; i++) {
            var r = _rows[i]
            if (_keep[r.k] === undefined) continue
            if (r.k === "Manual Address" && r.v === "—") continue
            if (r.k === "IPv6 Address") wide.push({ k: _keep[r.k], v: r.v, wide: true })
            else out.push({ k: _keep[r.k], v: r.v, wide: false })
        }
        out = out.concat(wide)
        for (var j = 0; j < out.length; j++) out[j].top = j < 2 && !out[j].wide
        return out
    }

    standardButtons: Dialog.Ok
    width: Math.round(880 * Theme.k)

    onOpened: if (footer && footer.count > 0) footer.itemAt(0).forceActiveFocus(Qt.TabFocus)

    contentItem: ColumnLayout {
        spacing: dlg._px(6)

        // One line: the host and what is shown (S8, Marcello 01/12/2026).
        Label {
            text: qsTr("%1 details").arg(dlg._name)
            textFormat: Text.PlainText
            font.family: Theme.family
            font.pixelSize: Theme.pxH2
            font.weight: Font.DemiBold
            color: Theme.text
            elide: Text.ElideRight
            Layout.maximumWidth: parent.width
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Math.round(8 * Theme.k)
            Layout.bottomMargin: Math.round(16 * Theme.k)
        }

        // Two columns of pairs (S8): the word above in the secondary colour, the value under it,
        // a hairline between the rows — half the height of one long column.
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Math.round(32 * Theme.k)
            rowSpacing: 0
            Repeater {
                model: dlg._list
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1          // the two columns share the width evenly
                    Layout.columnSpan: modelData.wide ? 2 : 1
                    Layout.alignment: Qt.AlignTop     // the two halves of a row start level
                    spacing: Math.round(4 * Theme.k)
                    Rectangle {
                        visible: !modelData.top
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        Layout.bottomMargin: Math.round(10 * Theme.k)
                        color: Theme.line
                    }
                    Label {
                        text: modelData.k
                        textFormat: Text.PlainText
                        font.family: Theme.family
                        font.pixelSize: Theme.pxSmall
                        color: Theme.text2
                    }
                    Label {
                        text: modelData.v
                        textFormat: Text.PlainText
                        font.family: Theme.family
                        font.pixelSize: Theme.pxBody
                        font.weight: Font.Medium
                        color: modelData.v === "—" ? Theme.text3 : Theme.text
                        wrapMode: Text.WrapAnywhere
                        Layout.fillWidth: true
                        Layout.bottomMargin: Math.round(12 * Theme.k)
                    }
                }
            }
        }
    }
}
