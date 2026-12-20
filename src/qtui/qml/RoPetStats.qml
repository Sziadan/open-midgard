import QtQuick

Item {
    id: panel
    required property var fields
    RoTheme { id: theme }
    component Caption: RoLabel {
        role: "caption"
        height: 16
        verticalAlignment: Text.AlignVCenter
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 9
        elide: Text.ElideRight
    }
    Caption { y: 0; width: 37; text: panel.fields.nameLabel || "Name" }
    RoLabel {
        x: 40; y: 0; width: parent.width - x
        text: panel.fields.name || ""
        elide: Text.ElideRight
    }
    Caption { y: 20; width: 34; text: panel.fields.levelLabel || "Level" }
    RoLabel { x: 36; y: 20; width: 26; text: panel.fields.level || ""; font.pixelSize: 11 }
    Column {
        y: 44; width: parent.width
        Repeater {
            id: petRows
            readonly property var entries: [
                {label: panel.fields.hungerLabel || "Hunger", value: panel.fields.hunger || ""},
                {label: panel.fields.bondLabel || "Intimacy", value: panel.fields.bond || ""},
                {label: panel.fields.accessoryLabel || "Accessory", value: panel.fields.accessory || ""}
            ]
            model: entries.length
            delegate: Item {
                required property int index
                readonly property var modelData: petRows.entries[index] ?? ({})
                width: panel.width; height: 26
                Rectangle { width: parent.width; height: 1; color: theme.rowAlt }
                Caption { y: 5; width: 66; text: modelData.label }
                RoLabel {
                    x: 68; width: parent.width - x; height: parent.height
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignRight
                    text: modelData.value
                    elide: Text.ElideRight
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 9
                }
            }
        }
    }
}
