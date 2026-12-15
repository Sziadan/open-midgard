import QtQuick

Item {
    id: slider
    RoTheme { id: theme }
    property real value: 0
    property real minimum: 0
    property real maximum: 100
    property real handleWidth: 8
    property real handleHeight: height + 4
    readonly property real fraction: Math.max(0, Math.min(1, (value-minimum)/Math.max(1, maximum-minimum)))
    Rectangle {
        y: Math.max(0, (parent.height-height)/2); width: parent.width; height: Math.min(6, parent.height)
        radius: height/2; color: theme.scrollTrack
        Rectangle { width: parent.width*slider.fraction; height: parent.height; radius: parent.radius; color: theme.focus }
    }
    Rectangle {
        x: Math.max(0, (parent.width-width)*slider.fraction); y: (parent.height-height)/2
        width: slider.handleWidth; height: slider.handleHeight; radius: Math.min(width,height)/2
        color: slider.enabled ? theme.button : theme.rowAlt
        border.width: 1; border.color: slider.enabled ? theme.focus : theme.fieldBorder
    }
}
