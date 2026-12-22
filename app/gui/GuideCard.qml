import QtQuick

import Theme 1.0

// The Card of the stream (OverlayManager::buildCardSurface), for the Guide's scenes: sections of rows,
// a red value where a row has a third entry. In the overlays' units, scaled by whoever shows it.
Rectangle {
    id: card
    // [ { title, rows: [[name, value, warn?]] } ]
    property var sections: []
    width: 360; height: col.height + 36
    radius: 14
    color: "#eb0f1519"; border.color: "#40ffffff"; border.width: 1.25
    Column {
        id: col
        x: 18; y: 18; width: parent.width - 36
        spacing: 10
        Repeater {
            model: card.sections
            Column {
                id: sect
                required property var modelData
                required property int index
                width: col.width; spacing: 5
                Rectangle { visible: sect.index > 0; width: parent.width; height: 1; color: "#26ffffff" }
                Text { text: sect.modelData.title; color: "#758790"; font.family: Theme.family; font.pixelSize: 14; font.weight: Font.Medium }
                Repeater {
                    model: sect.modelData.rows
                    Item {
                        width: col.width; height: 23
                        Text { text: modelData[0]; color: "#a2b2ba"; font.family: Theme.family; font.pixelSize: 16; anchors.verticalCenter: parent.verticalCenter }
                        Text { anchors.right: parent.right; text: modelData[1]; color: modelData[2] ? "#f87171" : "#f3f7f8"; font.family: "JetBrains Mono"; font.pixelSize: 16; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
            }
        }
    }
}
