import QtQuick

// Presentation only: native windows retain ownership of their input and state.
Item {
    id: control
    RoTheme { id: theme }
    property bool checked: false
    property bool exclusive: false
    property bool hovered: false
    property bool pressed: false
    property bool focused: false
    property string label: ""
    property bool fitLabel: false
    property string labelObjectName: ""
    property real labelVerticalPadding: 0
    property real indicatorSize: Math.min(theme.checkSize, height)
    implicitHeight: 20
    implicitWidth: caption.implicitWidth + indicatorSize + 6

    Rectangle {
        id: indicator
        y: (control.height - height) / 2
        width: Math.max(0, control.indicatorSize)
        height: width
        radius: control.exclusive ? width / 2 : 4
        color: !control.enabled ? theme.rowAlt : control.checked ? theme.focus
            : control.pressed ? theme.buttonPressed : control.hovered ? theme.buttonHover : theme.fieldFill
        border.width: 1
        border.color: control.focused || control.hovered || control.checked ? theme.titleTop : theme.bodyBorder
        Rectangle {
            visible: !control.exclusive && control.checked && control.enabled && !control.pressed
            x: 2; y: 1; width: Math.max(0, parent.width - 4); height: 2
            color: theme.sky; radius: 1
        }
        opacity: control.enabled ? 1 : 0.6
        Rectangle {
            visible: control.exclusive && control.checked
            // Equal insets keep both circles concentric when Qt rounds pixel positions.
            anchors.fill: parent
            anchors.margins: Math.round(parent.width * 0.28)
            radius: width / 2
            antialiasing: true
            color: control.enabled ? theme.titleText : theme.disabledText
        }
        // Two strokes avoid platform-dependent checkmark font rendering.
        Item {
            anchors.centerIn: parent
            width: parent.width * 0.65; height: parent.height * 0.65
            visible: control.checked && !control.exclusive
            Rectangle { x: parent.width * 0.08; y: parent.height * 0.48; width: parent.width * 0.4; height: 1.6; radius: 0.8; rotation: 45; transformOrigin: Item.Left; color: theme.titleText; antialiasing: true }
            Rectangle { x: parent.width * 0.35; y: parent.height * 0.76; width: parent.width * 0.73; height: 1.6; radius: 0.8; rotation: -48; transformOrigin: Item.Left; color: theme.titleText; antialiasing: true }
        }
    }
    RoLabel {
        id: caption
        objectName: control.labelObjectName
        x: indicator.width + 6; width: Math.max(0, control.width - x); y: -control.labelVerticalPadding; height: parent.height + 2 * control.labelVerticalPadding
        verticalAlignment: Text.AlignVCenter
        fontSizeMode: control.fitLabel ? Text.HorizontalFit : Text.FixedSize
        minimumPixelSize: 9
        elide: control.fitLabel ? Text.ElideRight : Text.ElideNone
        text: control.label
    }
}
