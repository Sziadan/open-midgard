import QtQuick

// Native hit testing and server encoding remain owned by the name controller.
RoField {
    id: field
    required property var edit
    visible: !!edit.visible
    x: edit.x || 0
    y: edit.y || 0
    width: edit.width || 0
    height: edit.height || 0
    editing: !!edit.focused
    clip: true
    RoFieldText { caretIndex: field.edit.cursor ?? text.length; text: field.edit.text || "" }
}
