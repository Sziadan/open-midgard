import QtQuick

Rectangle {
    id: caret
    property bool active: true
    property string value: ""
    property int position: 0
    RoTheme { id: theme }
    width: 1
    color: theme.ink
    visible: active
    function reset() {
        opacity = 1
        if (pulse.running) pulse.restart()
    }
    onValueChanged: reset()
    onPositionChanged: reset()
    Timer {
        id: pulse
        interval: 500
        running: caret.visible && caret.active
        repeat: true
        onRunningChanged: caret.opacity = 1
        onTriggered: caret.opacity = 1 - caret.opacity
    }
}
