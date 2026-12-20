import QtQuick

RoFrame {
    id: panel
    objectName: "prohibitionHistory"
    required property var history
    x: history.x || 0
    y: history.y || 0
    width: history.w || 0
    height: history.h || 0
    z: history.layer || 0
    visible: width > 0
    titleLabel: title
    RoWindowTitle { id: title; text: "Prohibition Log" }
    RoTheme { id: theme }
    Rectangle {
        x: 6; y: 62
        width: Math.max(0, panel.width - 12); height: 296
        color: theme.fieldFill
        border.color: theme.buttonBorder
        radius: theme.buttonRadius
    }
    RoRowRepeater {
        id: historyLines
        sourceRows: panel.history.lines || []
        RoLabel {
            required property int rowIndex
            readonly property var modelData: historyLines.rows[rowIndex] ?? ({})
            x: 10; y: modelData.y
            width: panel.width - 20; height: 18
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: modelData.text
        }
    }
    Repeater {
        id: historyButtons
        readonly property var entries: panel.history.buttons || []
        model: entries.length
        Item {
            id: control
            required property int index
            readonly property var modelData: historyButtons.entries[index] || ({})
            x: modelData.x; y: modelData.y
            width: modelData.w; height: modelData.h
            HoverHandler { id: hover }
            RoChromeButton {
                anchors.fill: parent
                visible: control.modelData.close
                label: control.modelData.label
                titleControl: true
                hovered: hover.hovered
                pressed: control.modelData.pressed
            }
            RoTextButton {
                anchors.fill: parent
                visible: !control.modelData.close
                label: control.modelData.label
                hovered: hover.hovered
                pressed: control.modelData.pressed
            }
        }
    }
}
