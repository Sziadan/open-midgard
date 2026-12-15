import QtQuick

// Native and Qt owners supply state and handle input. Narrow controls only
// draw the arrow, so a separate text editor can share the same row.
Rectangle {
    id: control
    RoTheme { id: theme }
    property string label: ""
    property bool open: false
    property bool hovered: false
    property bool pressed: false
    property bool arrowOnly: false
    property color labelColor: theme.ink
    property int labelSize: theme.numberSize
    radius: Math.min(theme.buttonRadius, width / 2)
    color: !enabled ? theme.rowAlt : pressed ? theme.buttonPressed
        : hovered || open ? theme.buttonHover : arrowOnly ? theme.button : theme.fieldFill
    border.color: open || pressed || hovered ? theme.focus : theme.buttonBorder
    RoLabel {
        visible: !control.arrowOnly
        x: theme.textInset; width: Math.max(0, arrow.x - x - theme.space)
        height: parent.height
        verticalAlignment: Text.AlignVCenter
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: Math.min(font.pixelSize, 10)
        elide: Text.ElideRight
        text: control.label
        font.pixelSize: control.labelSize
        color: control.enabled ? control.labelColor : theme.disabledText
    }
    RoScrollArrow {
        id: arrow
        width: control.arrowOnly ? parent.width : Math.min(parent.width, 18); height: parent.height
        anchors.right: parent.right
        color: "transparent"; down: !control.open
    }
}
