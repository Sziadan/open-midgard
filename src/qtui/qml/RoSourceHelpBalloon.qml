import QtQuick

Rectangle {
    id: helpBalloon
    property var helpData: ({})
    objectName: "sourceHelpBalloon"
    x: helpData.x || 0
    y: helpData.y || 0
    width: helpData.width || 0
    height: helpData.height || 0
    z: helpData.layer || 0
    visible: helpData.visible || false
    RoTheme { id: theme }
    color: helpData.transparent ? "transparent" : theme.tooltipBackground
    radius: theme.buttonRadius
    border.width: helpData.transparent ? 0 : 1
    border.color: theme.tooltipBorder
    clip: true

    RoRowRepeater {
        id: helpLines
        sourceRows: helpBalloon.helpData.lines || []
        delegate: RoLabel {
            required property int rowIndex
            required property int index
            readonly property string modelData: helpLines.rows[rowIndex] ?? ""
            x: 6
            y: 4 + index*((helpBalloon.helpData.lineHeight || 12)+4)
            width: parent.width-8
            height: helpBalloon.helpData.lineHeight || 12
            clip: true
            text: modelData
            color: helpBalloon.helpData.fontColor || theme.titleText
            textFormat: Text.PlainText
            font.family: theme.fontFamily
            font.pixelSize: helpBalloon.helpData.fontPixels || 12
        }
    }
}
