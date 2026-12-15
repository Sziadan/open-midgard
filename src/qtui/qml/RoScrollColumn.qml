import QtQuick

Item {
    id: column

    RoTheme { id: theme }

    property int buttonSize: 13
    property real thumbY: 0
    property real thumbHeight: 0

    readonly property int railButton: Math.max(0, Math.min(buttonSize, Math.floor(height / 2)))

    RoScrollArrow {
        width: parent.width
        height: column.railButton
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

    RoScrollArrow {
        y: Math.max(column.railButton, parent.height - column.railButton)
        width: parent.width
        height: column.railButton
        down: true
    }
}
