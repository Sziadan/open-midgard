import QtQuick

Item {
    id: column

    RoTheme { id: theme }

    property int buttonSize: 13
    property real thumbY: 0
    property real thumbHeight: 0

    readonly property int railButton: Math.max(0, Math.min(buttonSize, Math.floor(height / 2)))

    Rectangle {
        width: parent.width
        height: column.railButton
        radius: 2
        color: theme.button
        border.width: 1
        border.color: theme.buttonBorder
        Text {
            anchors.centerIn: parent
            text: "▴"
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: Math.max(8, column.railButton - 6)
        }
    }

    RoScrollBar {
        y: column.railButton
        width: parent.width
        height: Math.max(0, parent.height - column.railButton * 2)
        thumbX: 0
        thumbY: Math.max(0, column.thumbY - column.railButton)
        thumbWidth: parent.width
        thumbHeight: column.thumbHeight
    }

    Rectangle {
        y: Math.max(column.railButton, parent.height - column.railButton)
        width: parent.width
        height: column.railButton
        radius: 2
        color: theme.button
        border.width: 1
        border.color: theme.buttonBorder
        Text {
            anchors.centerIn: parent
            text: "▾"
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: Math.max(8, column.railButton - 6)
        }
    }
}
