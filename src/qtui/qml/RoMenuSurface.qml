import QtQuick

Rectangle {
    RoTheme { id: theme }
    gradient: Gradient {
        GradientStop { position: 0; color: theme.fieldFill }
        GradientStop { position: 1; color: theme.bodyBottom }
    }
    radius: theme.radius
    border.width: 1
    border.color: theme.bodyBorder
    antialiasing: true
}
