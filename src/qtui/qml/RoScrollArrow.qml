import QtQuick

Rectangle {
    id: arrow
    RoTheme { id: theme }
    property bool down: false
    color: theme.button
    radius: 3
    RoButtonIcon {
        symbol: arrow.down ? "▾" : "▴"
        extent: 8
        ink: theme.muted
    }
}
