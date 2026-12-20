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

    RoFrame { anchors.fill: parent; titleLabel: caption }
    RoWindowTitle { id: caption; text: window.status.title || "" }
    RoCompanionStats {
        x: 5; y: 23; width: 87; height: 144
        entries: window.status.stats || []
    }

    Repeater {
        id: statusGauges
        readonly property var entries: window.status.gauges || []
        model: entries.length
        delegate: RoGauge {
            required property int index
            readonly property var modelData: statusGauges.entries[index] ?? ({})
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
        id: statusTexts
        readonly property var entries: window.status.texts || []
        model: entries.length
        delegate: RoLabel {
            required property int index
            readonly property var modelData: statusTexts.entries[index] ?? ({})
            x: modelData.x
            y: modelData.y
            width: modelData.width
            text: modelData.text
            textFormat: Text.PlainText
            color: modelData.rightAligned ? theme.ink : theme.muted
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

    RoNameField { edit: window.status.nameEdit || ({}) }
}
