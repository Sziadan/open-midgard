import QtQuick

Item {
    id: whispers
    property var windows: []
    Repeater {
        id: whisperPanels
        readonly property var entries: whispers.windows || []
        model: entries.length
        delegate: Item {
            id: window
            parent: whispers.parent
            required property int index
            readonly property var modelData: whisperPanels.entries[index] || ({})
            objectName: "sourceWhisperWindow"+index
            x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
            visible: modelData.visible; z: modelData.layer
            RoTheme { id: theme }
            RoFrame { anchors.fill: parent; titleLabel: windowCaption }
            RoLabel { id: windowCaption; role: "title"; x: 9; y: 1; width: Math.max(0,parent.width-30); height: 15; clip: true; elide: Text.ElideRight; text: "With  "+window.modelData.title; color: theme.titleText; textFormat: Text.PlainText; font.family: theme.fontFamily; font.pixelSize: 12 }
            Rectangle {
                readonly property var bounds: window.modelData.history
                objectName: window.objectName+"History"
                x: bounds.x; y: bounds.y; width: bounds.width; height: bounds.height
                color: theme.fieldFill; clip: true
                RoRowRepeater {
                    id: whisperLines
                    sourceRows: window.modelData.rows || []
                    delegate: RoChatHistoryLine {
                        readonly property var modelData: whisperLines.rows[rowIndex] ?? ({})
                        objectName: window.objectName+"Row"+rowIndex
                        scrollVisible: !!window.modelData.scrollVisible
                        text: modelData.text
                        color: modelData.color
                    }
                }
            }
            RoField {
                readonly property var bounds: window.modelData.edit
                editing: !!window.modelData.focused
                objectName: window.objectName+"Edit"
                x: bounds.x; y: bounds.y; width: bounds.width; height: bounds.height; clip: true
                RoFieldText { caretIndex: window.modelData.cursor ?? text.length; text: window.modelData.input; color: theme.ink; font.family: theme.fontFamily; font.pixelSize: 12 }
            }
            RoChromeButton { x: window.modelData.close.x; y: 3; width: window.modelData.close.width || 12; height: 12; label: "X"; titleControl: true }
            RoResizeGrip { x: window.modelData.resizer.x; y: window.modelData.resizer.y }
            RoSourceScrollBar {
                trackBounds: window.modelData.scrollTrack; thumbBounds: window.modelData.scrollThumb
                upBounds: window.modelData.scrollUp; downBounds: window.modelData.scrollDown
                shown: window.modelData.scrollVisible; arrowPrefix: window.objectName+"ScrollArrow"
            }
        }
    }
}
