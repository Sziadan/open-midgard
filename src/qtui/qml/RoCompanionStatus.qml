import QtQuick

Item {
    id: window
    objectName: "companionStatusPanel"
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
        delegate: RoGauge {
            required property var modelData
            required property int index
            x: modelData.x
            y: modelData.y
            width: modelData.width
            height: modelData.height
            maximum: width
            value: modelData.filledWidth
            fillColor: window.gaugeFill(index)
            showText: false
        }
    }

    Repeater {
        model: window.status.texts
        delegate: RoLabel {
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
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 10
            elide: Text.ElideRight
            horizontalAlignment: modelData.rightAligned ? Text.AlignRight : Text.AlignLeft
        }
    }

    Repeater {
        id: statusButtons
        readonly property var entries: window.status.buttons || []
        model: entries.length
        delegate: Item {
            required property int index
            readonly property var modelData: statusButtons.entries[index] || ({})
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

    RoField {
        readonly property var edit: window.status.nameEdit
        visible: edit.visible || false
        x: edit.x || 0
        y: edit.y || 0
        width: edit.width || 0
        height: edit.height || 0
        editing: !!edit.focused
        clip: true
        RoFieldText {
            text: parent.edit.text || ""
            elide: parent.editing ? Text.ElideLeft : Text.ElideRight
        }
    }
}
