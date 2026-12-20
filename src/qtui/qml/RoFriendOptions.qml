import QtQuick

Item {
    id: options
    property var optionData: ({})
    objectName: "sourceFriendOptions"
    x: optionData.x || 0; y: optionData.y || 0; width: optionData.width || 0; height: optionData.height || 0
    z: optionData.layer || 0; visible: optionData.visible || false
    RoTheme { id: theme }
    RoFrame { anchors.fill: parent; titleLabel: windowCaption }
    RoLabel { id: windowCaption; objectName: "sourceFriendOptionsCaption"; x: 8; y: 1; width: Math.max(0, parent.width-28); height: theme.titleHeight-2; text: options.optionData.caption || ""; role: "title"; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight }
    Repeater {
        id: friendChecks
        readonly property var entries: options.optionData.checks || []
        model: entries.length
        delegate: Item {
            required property int index
            readonly property var modelData: friendChecks.entries[index] ?? ({})
            objectName: "sourceFriendCheck"+index
            id: row
            x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
            RoCheckBox {
                objectName: "sourceFriendCheckControl"+row.index
                width: Math.max(0, Math.min(row.width, options.width - row.x - 8)); height: parent.height
                checked: row.modelData.checked || false
                label: row.modelData.label || ""
                labelObjectName: "sourceFriendCheckLabel"+row.index
                fitLabel: true
                labelVerticalPadding: 2
            }
        }
    }
    RoChromeButton {
        readonly property var button: options.optionData.close || ({})
        objectName: "sourceFriendOptionsClose"
        x: button.x || 0; y: button.y || 0; width: button.width || 0; height: button.height || 0
        titleControl: true
        label: "X"
        pressed: button.state === 2
        hovered: button.state === 1
    }
}
