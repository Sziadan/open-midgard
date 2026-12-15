import QtQuick

Item {
    RoTheme { id: theme }
    implicitWidth: 14; implicitHeight: 14
    Repeater {
        model: 3
        Rectangle {
            required property int index
            x: parent.width - 3 - index * 3; y: parent.height - 3
            width: 3 + index * 4; height: 1
            rotation: -45; transformOrigin: Item.Right
            radius: 0.5; color: theme.muted; antialiasing: true
        }
    }
}
