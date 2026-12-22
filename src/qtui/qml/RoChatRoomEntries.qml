import QtQuick

Item {
    id: entries
    RoTheme { id: theme }
    property var titleItems: []
    property var passwordData: ({})
    RoRowRepeater {
        id: roomTitles
        sourceRows: entries.titleItems || []
        delegate: Item {
            parent: entries.parent
            required property int rowIndex
            required property int index
            readonly property var modelData: roomTitles.rows[rowIndex] ?? ({})
            objectName: "sourceChatRoomWorldTitle"+index
            x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
            z: modelData.layer; visible: modelData.visible; clip: true
            Rectangle { anchors.fill: parent; color: theme.bodyTop; radius: theme.buttonRadius; border.width: 1; border.color: theme.bodyBorder }
            RoBasicMenuIcon { x: 7; y: 6; width: 18; height: 18; icon: "comm"; ink: theme.focus; paper: theme.bodyTop }
            RoLabel {
                objectName: "sourceChatRoomWorldTitleText"+parent.index
                x: 31; y: 8; width: parent.width-34; height: 15; clip: true
                text: parent.modelData.text; color: theme.ink; font.pixelSize: 12; font.family: theme.fontFamily; textFormat: Text.PlainText
            }
        }
    }
    Item {
        parent: entries.parent
        id: password
        objectName: "sourceChatRoomPassword"
        x: entries.passwordData.x || 0; y: entries.passwordData.y || 0
        width: entries.passwordData.width || 0; height: entries.passwordData.height || 0
        z: entries.passwordData.layer || 0; visible: entries.passwordData.visible || false
        RoFrame { anchors.fill: parent; showTitle: false }
        RoLabel {
            objectName: "sourceChatRoomPasswordPrompt"
            x: 15; y: 6; width: parent.width-30; height: 15; clip: true
            text: entries.passwordData.prompt || ""; color: theme.ink; font.pixelSize: 12; font.family: theme.fontFamily; textFormat: Text.PlainText
        }
        RoField {
            editing: !!entries.passwordData.focused
            x: 15; y: 22; width: 90; height: 16; clip: true
            RoFieldText {
                objectName: "sourceChatRoomPasswordMask"
                caretIndex: entries.passwordData.cursor ?? text.length; text: entries.passwordData.masked || ""; color: theme.ink; font.pixelSize: 12; font.family: theme.fontFamily
            }
        }
        RoTextButton {
            objectName: "sourceChatRoomPasswordOk"
            x: entries.passwordData.okX || 0; y: entries.passwordData.okY || 0
            width: entries.passwordData.okWidth || 0; height: entries.passwordData.okHeight || 0
            pressed: !!entries.passwordData.pressedOk; label: "OK"; labelSize: 11
        }
    }
}
