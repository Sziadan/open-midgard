import QtQuick

Item {
    id: commandList
    property var commandData: ({})
    objectName: "sourceCommandList"
    RoTheme { id: theme }
    x: commandData.x || 0
    y: commandData.y || 0
    width: commandData.width || 0
    height: commandData.height || 0
    z: commandData.layer || 0
    visible: commandData.visible || false

    RoFrame { anchors.fill: parent; titleLabel: windowCaption }

    RoLabel {
        id: windowCaption
        z: 6
        objectName: "sourceCommandListTitle"
        x: 22
        y: 2
        width: parent.width - 40
        height: 14
        clip: true
        text: commandList.commandData.title || ""
        color: theme.titleText
        textFormat: Text.PlainText
        font.family: theme.fontFamily
        font.pixelSize: theme.titleSize
        font.weight: Font.DemiBold
    }

    Item {
        id: tabRail
        z: 6
        readonly property var tabData: commandList.commandData.tab || ({})
        readonly property int tabState: tabData.state || 0
        objectName: "sourceCommandListTab"
        x: tabData.x || 0
        y: tabData.y || 0
        width: tabData.width || 0
        height: tabData.height || 0
        Rectangle {
            x: parent.width + 3; width: Math.max(0, commandList.width - x - 1)
            height: Math.max(0, commandList.height - tabRail.y - 6)
            color: theme.fieldFill; border.color: theme.buttonBorder
        }
        Repeater {
            model: ["ON\nOFF", "EXE", "WIN"]
            delegate: RoTabButton {
                required property string modelData
                required property int index
                y: index * tabRail.height / 3
                width: tabRail.width; height: tabRail.height / 3
                side: true; join: 4
                selected: index === tabRail.tabState
                label: modelData; labelSize: 8
            }
        }
    }

    Repeater {
        id: commandButtons
        readonly property var entries: commandList.commandData.buttons || []
        model: entries.length
        delegate: RoChromeButton {
            z: 6
            required property int index
            readonly property var modelData: commandButtons.entries[index] || ({})
            objectName: "sourceCommandListButton" + modelData.id
            x: modelData.x
            y: modelData.y
            width: modelData.width
            height: modelData.height
            titleControl: true
            pressed: modelData.state === 2
            hovered: modelData.state === 1
            label: modelData.id === 135 ? "X" : "B"
        }
    }

    RoRowRepeater {
        id: commandRows
        sourceRows: commandList.commandData.rows || []
        delegate: Item {
            z: 6
            required property int rowIndex
            readonly property var modelData: commandRows.rows[rowIndex] ?? ({})
            objectName: "sourceCommandListRow" + modelData.index
            x: modelData.x
            y: modelData.y
            width: modelData.width
            height: modelData.height + 2
            Rectangle {
                x: 1
                y: 2
                width: parent.width - 2
                height: 18
                radius: 3
                color: parent.modelData.selected ? theme.rowSelected : "transparent"
            }
            RoLabel {
                x: parent.modelData.textOffset
                y: 3
                width: parent.width - parent.modelData.textOffset
                text: parent.modelData.caption || ""
                color: theme.ink
                textFormat: Text.PlainText
                font.family: theme.fontFamily
                font.pixelSize: 12
                elide: Text.ElideRight
            }
            RoCheckBox {
                visible: !!parent.modelData.hasIndicator
                x: 2; y: 4; width: 13; height: 13
                checked: !!parent.modelData.on
            }
        }
    }

    RoScrollBar {
        z: 6
        objectName: "sourceCommandListScroll"
        readonly property var scroll: commandList.commandData.scroll || ({})
        readonly property var track: scroll.track || ({})
        readonly property var thumb: scroll.thumb || ({})
        readonly property int upHeight: (scroll.up || {}).height || 0
        readonly property int downHeight: (scroll.down || {}).height || 0
        visible: !!scroll.visible
        x: track.x || 0
        y: (track.y || 0) + upHeight
        width: track.width || 0
        height: Math.max(0, (track.height || 0) - upHeight - downHeight)
        thumbX: 0
        thumbY: Math.max(0, (thumb.y || 0) - y)
        thumbWidth: width
        thumbHeight: thumb.height || 0
    }
}
