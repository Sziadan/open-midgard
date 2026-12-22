import QtQuick

// Read-only projection of an editor owned by the native window.
TextInput {
    id: field
    property int caretIndex: text.length
    property string caretName: ""
    readOnly: true
    activeFocusOnPress: false
    cursorVisible: false
    cursorPosition: Math.min(text.length, caretIndex < 0 ? text.length : caretIndex)
    color: theme.ink
    font.family: theme.fontFamily
    font.pixelSize: theme.fontSize
    RoTheme { id: theme }
    x: theme.textInset
    width: Math.max(0, parent.width - 2 * x)
    height: parent.height
    verticalAlignment: TextInput.AlignVCenter
    clip: true
    property bool showCaret: !!parent && !!parent.editing
    RoCaret {
        objectName: field.caretName
        position: field.cursorPosition
        active: parent.showCaret
        value: parent.text
        x: Math.max(0, Math.min(parent.width - width, field.cursorRectangle.x))
        height: Math.min(15, parent.height - 2)
        anchors.verticalCenter: parent.verticalCenter
    }
}
