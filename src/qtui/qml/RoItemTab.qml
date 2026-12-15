import QtQuick

// Storage uses native hit testing. Inventory routes clicks through Qt.
Item {
    id: tab
    RoTheme { id: theme }
    property string label: ""
    readonly property bool side: true
    property bool selected: false
    property bool interactive: false
    signal clicked()
    width: 32
    height: 27

    Rectangle {
        x: 3; y: 2; width: tab.width - x; height: tab.height - 4
        radius: 5
        color: tab.selected ? theme.fieldFill : pointer.pressed ? theme.buttonPressed
            : pointer.containsMouse ? theme.buttonHover : "transparent"
        Rectangle {
            visible: tab.selected
            anchors.right: parent.right
            width: parent.radius + 1; height: parent.height
            color: parent.color
        }
        Rectangle {
            visible: tab.selected
            x: 1; y: 5; width: 2; height: parent.height - 10
            radius: 1; color: theme.focus
        }
    }
    RoLabel {
        anchors.fill: parent; anchors.leftMargin: 4
        text: tab.label; font.pixelSize: 10
        font.weight: tab.selected ? Font.DemiBold : Font.Normal
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        color: tab.selected ? theme.titleTop : theme.muted
    }
    MouseArea {
        id: pointer
        anchors.fill: parent
        enabled: tab.interactive; hoverEnabled: tab.interactive
        onClicked: tab.clicked()
    }
}
