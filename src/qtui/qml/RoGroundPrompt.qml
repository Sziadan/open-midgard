import QtQuick

RoFrame {
    id: panel
    required property var prompt
    objectName: "groundSkillPrompt"
    RoTheme { id: theme }
    x: prompt.x
    y: prompt.y
    width: prompt.w
    height: prompt.h
    z: prompt.layer
    opacity: prompt.opacity
    titleLabel: title
    RoWindowTitle { id: title; text: panel.prompt.title }
    RoLabel {
        x: panel.prompt.fieldX
        y: 25
        width: panel.prompt.fieldW
        height: 18
        text: panel.prompt.prompt
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    RoDraftField {
        objectName: "groundSkillDraft"
        draft: panel.prompt
        x: draft.fieldX
        y: draft.fieldY
        width: draft.fieldW
        height: draft.fieldH
    }
    Rectangle {
        x: 12
        y: 81
        width: panel.width - 24
        height: 1
        color: theme.divider
    }
    Repeater {
        id: promptButtons
        readonly property var entries: panel.prompt.buttons || []
        model: entries.length
        RoTextButton {
            required property int index
            readonly property var modelData: promptButtons.entries[index] ?? ({})
            x: modelData.x
            y: modelData.y
            width: modelData.w
            height: modelData.h
            label: modelData.ok ? "OK" : "Cancel"
            labelSize: theme.numberSize
            primary: modelData.ok
            pressed: modelData.state === 2
            hovered: modelData.state === 1
        }
    }
}
