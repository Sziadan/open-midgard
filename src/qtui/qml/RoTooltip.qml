import QtQuick

Rectangle {
    id: bubble
    property alias text: caption.text
    property alias labelSize: caption.font.pixelSize
    property int paddingX: 6
    property int paddingY: 4
    RoTheme { id: theme }
    color: theme.tooltipBackground
    border.color: theme.tooltipBorder
    radius: theme.buttonRadius
    implicitWidth: caption.implicitWidth + 2 * paddingX
    implicitHeight: caption.implicitHeight + 2 * paddingY
    RoLabel {
        id: caption
        x: bubble.paddingX; y: bubble.paddingY
        width: Math.max(0, bubble.width - 2 * x)
        color: theme.titleText
        wrapMode: Text.Wrap
    }
}
