import QtQuick

// Native tabs stay passive. Qt-owned panels opt in to pointer handling.
Item {
    id: tab
    RoTheme { id: theme }
    property string label: ""
    property int labelSize: 11
    property bool selected: false
    property bool side: false
    property bool interactive: false
    property color panelColor: theme.fieldFill
    property color activeInk: theme.titleTop
    property int join: 0
    signal clicked()

    // Clip only the two corners facing the panel. The selected fill continues
    // through the panel rule without extending the pointer target.
    Item {
        width: tab.width + (tab.selected && tab.side ? tab.join : 0)
        height: tab.height + (tab.selected && !tab.side ? tab.join : 0)
        clip: true
        Rectangle {
            x: tab.side ? 1 : 0
            y: tab.side ? 1 : (tab.selected ? 0 : 2)
            width: parent.width - x + (tab.side ? radius + 1 : 0)
            height: parent.height - y + (tab.side ? -1 : radius + 1)
            radius: theme.buttonRadius
            color: tab.selected ? tab.panelColor : pointer.pressed ? theme.buttonPressed
                : pointer.containsMouse ? theme.buttonHover : theme.rowAlt
            border.color: tab.selected ? theme.bodyBorder : theme.divider
        }
        Rectangle {
            visible: !tab.selected
            anchors.right: parent.right; anchors.bottom: parent.bottom
            width: tab.side ? 1 : parent.width
            height: tab.side ? parent.height : 1
            color: theme.buttonBorder
        }
        Rectangle {
            visible: tab.selected
            x: tab.side ? 1 : 6
            y: tab.side ? 6 : 0
            width: tab.side ? 2 : Math.max(0, tab.width - 12)
            height: tab.side ? Math.max(0, tab.height - 12) : 2
            color: theme.focus; radius: 1
        }
    }
    RoLabel {
        anchors.fill: parent
        anchors.leftMargin: tab.side ? 3 : 2
        anchors.rightMargin: tab.side ? (tab.selected ? -Math.max(0, tab.join - 1) : 0) : 2
        anchors.topMargin: tab.side ? 0 : 1
        text: tab.label
        color: !tab.enabled ? theme.disabledText : tab.selected ? tab.activeInk : theme.muted
        font.pixelSize: tab.labelSize
        font.weight: tab.selected ? Font.DemiBold : Font.Normal
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: Math.min(font.pixelSize, 10)
        elide: Text.ElideRight
    }
    MouseArea {
        id: pointer
        anchors.fill: parent
        enabled: tab.interactive
        hoverEnabled: tab.interactive
        onClicked: tab.clicked()
    }
}
