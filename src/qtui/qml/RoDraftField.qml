import QtQuick

// Native editors own focus, validation, selection and server encoding.
RoField {
    id: field
    required property var draft
    property bool scrollToEnd: false
    property string placeholder: ""
    RoTheme { id: theme }
    editing: !!draft.focused
    readonly property bool hasCaret: editing && draft.caret !== false
    Item {
        anchors.fill: parent
        anchors.margins: 2
        clip: true
        Rectangle {
            visible: field.editing && width > 0
            x: (field.draft.selectionStart || 0) - 2
            width: Math.max(0, (field.draft.selectionEnd || 0) - (field.draft.selectionStart || 0))
            height: field.draft.composing ? 1 : parent.height
            anchors.bottom: parent.bottom
            color: field.draft.composing ? theme.focus : theme.rowSelected
        }
        RoLabel {
            id: draftText
            x: field.scrollToEnd ? Math.min(3, parent.width - width - 2) : 1
            anchors.verticalCenter: parent.verticalCenter
            text: field.draft.text || ""
        }
        RoLabel {
            x: 4
            anchors.verticalCenter: parent.verticalCenter
            visible: !draftText.text && !field.editing
            text: field.placeholder
            color: theme.muted
            font.pixelSize: theme.numberSize
        }
        RoCaret {
            active: field.hasCaret
            value: draftText.text
            position: field.draft.cursor || 0
            x: field.scrollToEnd ? draftText.x + draftText.width : field.draft.cursor - 2
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: Math.min(15, parent.height)
            color: theme.ink
        }
    }
}
