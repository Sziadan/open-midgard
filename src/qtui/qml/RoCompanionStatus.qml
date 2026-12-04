import QtQuick

Item {
    id: window
    required property var status
    RoTheme { id: theme }
    x: status.x
    y: status.y
    z: status.layer
    width: status.width
    height: status.height

    function gaugeFill(index) {
        if (index === 0)
            return theme.hp
        if (index === 1)
            return theme.sp
        if (index === 3)
            return theme.warning
        return theme.experience
    }

    RoFrame { anchors.fill: parent }

    Repeater {
        model: window.status.gauges
        delegate: Rectangle {
            required property var modelData
            required property int index
            x: modelData.x
            y: modelData.y
            width: modelData.width
            height: modelData.height
            radius: 2
            color: theme.gaugeTrack
            Rectangle {
                width: parent.modelData.filledWidth
                height: parent.height
                radius: 2
                color: window.gaugeFill(parent.index)
            }
        }
    }

    Repeater {
        model: window.status.texts
        delegate: Text {
            required property var modelData
            x: modelData.x
            y: modelData.y
            width: modelData.width
            text: modelData.text
            textFormat: Text.PlainText
            color: modelData.y < 16 ? theme.titleText : theme.ink
            font.family: theme.fontFamily
            font.pixelSize: modelData.y < 16 ? theme.titleSize : 12
            font.weight: modelData.y < 16 ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
            horizontalAlignment: modelData.rightAligned ? Text.AlignRight : Text.AlignLeft
        }
    }

    Repeater {
        model: window.status.buttons
        delegate: Item {
            required property var modelData
            x: modelData.x
            y: modelData.y
            width: modelData.width
            height: modelData.height
            RoChromeButton {
                id: closeButton
                anchors.fill: parent
                visible: parent.modelData.label === "×" || parent.width <= 16
                titleControl: true
                label: "X"
            }
            RoTextButton {
                anchors.fill: parent
                visible: !closeButton.visible
                label: parent.modelData.label || ""
                labelSize: 10
            }
        }
    }

    Rectangle {
        readonly property var edit: window.status.nameEdit
        visible: edit.visible || false
        x: edit.x || 0
        y: edit.y || 0
        width: edit.width || 0
        height: edit.height || 0
        radius: 3
        color: edit.focused ? theme.rowSelected : theme.fieldFill
        border.width: 1
        border.color: edit.focused ? theme.focus : theme.fieldBorder
        clip: true
        Text {
            anchors.fill: parent
            anchors.leftMargin: 3
            text: parent.edit.text || ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 12
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }
}
