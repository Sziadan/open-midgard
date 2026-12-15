import QtQuick 2.15

Rectangle {
    id: bar

    RoTheme { id: theme }

    property real thumbX: 0
    property real thumbY: 0
    property real thumbWidth: 0
    property real thumbHeight: 0
    property string thumbObjectName: ""

    color: theme.scrollTrack
    radius: 3
    border.width: 0
    antialiasing: true
    clip: true

    Rectangle {
        objectName: bar.thumbObjectName
        x: Math.max(0, Math.min(bar.width, bar.thumbX + 2))
        y: Math.max(0, Math.min(bar.height, bar.thumbY + 1))
        width: Math.max(0, Math.min(bar.width - x, bar.thumbWidth - 4))
        height: Math.max(0, Math.min(bar.height - y, bar.thumbHeight - 2))
        visible: bar.thumbWidth > 0 && bar.thumbHeight > 0
        radius: Math.min(width, height) / 2
        color: theme.scrollThumb
        antialiasing: true
    }
}
