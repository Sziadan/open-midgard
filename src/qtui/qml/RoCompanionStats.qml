import QtQuick

Rectangle {
    id: panel
    required property var entries
    RoTheme { id: theme }
    radius: theme.buttonRadius
    color: theme.rowAlt
    Column {
        anchors.fill: parent
        Repeater {
            id: companionRows
            readonly property var entries: panel.entries || []
            model: entries.length
            delegate: Item {
                required property int index
                readonly property var modelData: companionRows.entries[index] ?? ({})
                width: panel.width
                height: 18
                RoLabel {
                    x: 4; width: 34; height: parent.height
                    text: modelData.label
                    role: "caption"
                    verticalAlignment: Text.AlignVCenter
                }
                RoLabel {
                    x: 38; width: parent.width - x - 4; height: parent.height
                    text: modelData.value
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignVCenter
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 9
                }
            }
        }
    }
}
