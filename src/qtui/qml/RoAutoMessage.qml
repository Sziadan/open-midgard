import QtQuick

Item {
    id: editor
    property var editorData: ({})
    objectName: "sourceAutoMessage"
    x: editorData.x || 0; y: editorData.y || 0; width: editorData.width || 0; height: editorData.height || 0
    visible: editorData.visible || false; z: editorData.layer || 0
    RoTheme { id: theme }
    RoFrame { anchors.fill: parent; showTitle: false }
    RoLabel { objectName: "sourceAutoPrompt"; x: 15; y: 4; width: Math.max(0, parent.width - 30); height: 16; clip: true; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight; text: editor.editorData.prompt || ""; textFormat: Text.PlainText; color: theme.ink; font.family: theme.fontFamily; font.pixelSize: 12 }
    RoField {
        editing: !!editor.editorData.focused
        objectName: "sourceAutoEdit"; x: 15; y: 22; width: 203; height: 16; clip: true
        Rectangle { x: input.x; y: 1; width: Math.min(input.width, input.implicitWidth); height: parent.height - 2; color: theme.focus; visible: !!editor.editorData.selected && input.text.length > 0 }
        RoFieldText { id: input; caretIndex: editor.editorData.cursor ?? text.length; text: editor.editorData.input || ""; color: editor.editorData.selected?theme.titleText:theme.ink; font.family: theme.fontFamily; font.pixelSize: 12 }
    }
    RoNativeButton {
        objectName: "sourceAutoOK"
        button: editor.editorData.button || ({})
        label: "OK"
    }
}
