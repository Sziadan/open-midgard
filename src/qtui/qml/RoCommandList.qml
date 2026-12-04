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

    RoFrame { anchors.fill: parent }

    Text {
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
            anchors.fill: parent
            color: theme.bodyBottom
        }
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: theme.divider
        }
        Repeater {
            model: ["ON/OFF", "EXE", "WIN"]
            delegate: Item {
                id: tab
                required property string modelData
                required property int index
                readonly property bool selected: index === tabRail.tabState
                y: index * tabRail.height / 3
                width: tabRail.width
                height: tabRail.height / 3
                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: 2
                    anchors.rightMargin: 3
                    anchors.topMargin: index === 0 ? 3 : 1
                    anchors.bottomMargin: index === 2 ? 3 : 1
                    radius: 3
                    color: tab.selected ? theme.rowSelected : "transparent"
                }
                Rectangle {
                    visible: tab.selected
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: 2
                    height: parent.height - 12
                    radius: 1
                    color: theme.focus
                }
                Column {
                    anchors.centerIn: parent
                    width: parent.width - 2
                    spacing: 0
                    Text {
                        width: parent.width
                        text: tab.modelData === "ON/OFF" ? "ON" : tab.modelData
                        color: tab.selected ? theme.ink : theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 9
                        font.weight: tab.selected ? Font.DemiBold : Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Text {
                        visible: tab.modelData === "ON/OFF"
                        width: parent.width
                        text: "OFF"
                        color: tab.selected ? theme.ink : theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 9
                        font.weight: tab.selected ? Font.DemiBold : Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
        }
    }

    Repeater {
        model: commandList.commandData.buttons || []
        delegate: RoChromeButton {
            z: 6
            required property var modelData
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

    Repeater {
        model: commandList.commandData.rows || []
        delegate: Item {
            z: 6
            required property var modelData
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
            Text {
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
            Rectangle {
                visible: parent.modelData.hasIndicator
                x: 2
                y: 4
                width: 13
                height: 13
                radius: 3
                color: parent.modelData.on ? theme.focus : theme.fieldFill
                border.width: 1
                border.color: parent.modelData.on ? theme.focus : theme.buttonBorder
                Text {
                    anchors.centerIn: parent
                    text: parent.parent.modelData.on ? "\u2713" : ""
                    color: theme.titleText
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    font.bold: true
                }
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
