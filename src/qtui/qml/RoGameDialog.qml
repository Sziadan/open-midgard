import QtQuick

RoFrame {
    id: dialog
    objectName: "gameDecision"
    required property string heading
    required property string message
    required property var actions
    required property bool editing
    required property bool deletion
    property alias entry: editor.text
    property int choice: -1
    property string warning: ""
    width: 408
    height: content.y + content.height + 16
    titleLabel: caption
    showShadow: false
    focus: true
    RoTheme { id: theme }
    RoWindowTitle { id: caption; text: dialog.heading }
    Keys.onEscapePressed: choice = 0
    Keys.onReturnPressed: if (choice < 0) choice = 0
    Keys.onEnterPressed: if (choice < 0) choice = 0
    Column {
        id: content
        x: 16; y: 34; width: parent.width - 32
        spacing: 12
        RoLabel {
            width: parent.width
            text: dialog.message
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }
        RoField {
            width: parent.width; height: 32
            visible: dialog.editing
            editing: editor.activeFocus
            TextInput {
                id: editor
                objectName: "decisionInput"
                anchors.fill: parent; anchors.margins: 6
                focus: dialog.editing
                clip: true
                color: theme.ink
                font.family: theme.fontFamily; font.pixelSize: 13
                verticalAlignment: TextInput.AlignVCenter
                maximumLength: dialog.deletion ? 39 : 23
                echoMode: dialog.deletion ? TextInput.Password : TextInput.Normal
                selectionColor: theme.focus; selectedTextColor: theme.selectionText
                onAccepted: dialog.choice = dialog.deletion ? 0 : 1
            }
        }
        RoLabel {
            visible: !!text
            text: dialog.warning
            color: theme.danger
            onTextChanged: if (text) editor.forceActiveFocus()
        }
        Grid {
            anchors.horizontalCenter: parent.horizontalCenter
            columns: 2; spacing: 8
            Repeater {
                model: dialog.actions
                RoTextButton {
                    required property int index
                    required property string modelData
                    objectName: "decisionAction" + index
                    width: 184; height: 30
                    label: modelData
                    primary: index === 0
                    activeFocusOnTab: true
                    hovered: mouse.containsMouse || activeFocus
                    pressed: mouse.pressed
                    Keys.onSpacePressed: dialog.choice = index
                    Keys.onReturnPressed: dialog.choice = index
                    Keys.onEnterPressed: dialog.choice = index
                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: dialog.choice = parent.index
                    }
                }
            }
        }
    }
}
