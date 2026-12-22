import QtQuick

Item {
    id: room
    property var roomData: ({})
    objectName: "sourceChatRoomWindow"
    x: roomData.x || 0; y: roomData.y || 0
    width: roomData.width || 0; height: roomData.height || 0
    visible: roomData.visible || false
    z: roomData.layer || 0
    RoTheme { id: theme }
    RoFrame { anchors.fill: parent; titleLabel: windowCaption }
    RoLabel { id: windowCaption; objectName: "sourceChatRoomTitle"; role: "title"; x: 9; y: 2; width: Math.max(0, parent.width - 30); height: 15; clip: true; elide: Text.ElideRight; text: room.roomData.title || ""; textFormat: Text.PlainText; color: "white"; font.pixelSize: 12 }
    Rectangle {
        readonly property var bounds: room.roomData.history || ({})
        objectName: "sourceChatRoomHistory"
        x: bounds.x || 0; y: bounds.y || 0; width: bounds.width || 0; height: bounds.height || 0
        color: theme.fieldFill; clip: true
        RoRowRepeater {
            id: roomLines
            sourceRows: room.roomData.rows || []
            delegate: RoChatHistoryLine {
                readonly property var modelData: roomLines.rows[rowIndex] ?? ({})
                objectName: "sourceChatRoomRow"+rowIndex
                scrollVisible: !!room.roomData.scrollVisible
                text: modelData.text
                color: modelData.color
            }
        }
    }
    Rectangle {
        readonly property var bounds: room.roomData.members || ({})
        objectName: "sourceChatRoomMembers"
        x: bounds.x || 0; y: bounds.y || 0; width: bounds.width || 0; height: bounds.height || 0
        color: theme.fieldFill; clip: true
        RoRowRepeater {
            id: memberRows
            sourceRows: room.roomData.memberRows || []
            delegate: Rectangle {
                required property int rowIndex
                required property int index
                readonly property var modelData: memberRows.rows[rowIndex] ?? ({})
                x: 0; y: 14*index; width: parent.width; height: 14
                color: "transparent"
                Rectangle { y: 1; width: parent.width; height: 14; color: parent.modelData.selected?theme.rowSelected:"transparent" }
                RoLabel { x: theme.textInset; y: 0; verticalAlignment: Text.AlignVCenter; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight; width: Math.max(0,parent.width-2*x-(room.roomData.memberScrollVisible?13:0)); height: 14; clip: true; text: parent.modelData.name; textFormat: Text.PlainText; color: parent.modelData.color; font.pixelSize: 11 }
            }
        }
    }
    RoField {
        readonly property var bounds: room.roomData.edit || ({})
        editing: !!room.roomData.focused
        objectName: "sourceChatRoomEdit"
        x: bounds.x || 0; y: bounds.y || 0; width: bounds.width || 0; height: bounds.height || 0
        clip: true
        RoFieldText { caretIndex: room.roomData.cursor ?? text.length; text: room.roomData.input || ""; color: theme.ink; font.pixelSize: 12 }
    }
    RoChromeButton { x: (room.roomData.close || {}).x || 0; y: 3; width: 12; height: 12; label: "X"; titleControl: true }
    RoResizeGrip { x: (room.roomData.resizer || {}).x || 0; y: (room.roomData.resizer || {}).y || 0 }
    RoSourceScrollBar {
        trackBounds: room.roomData.scrollTrack || ({}); thumbBounds: room.roomData.scrollThumb || ({})
        upBounds: room.roomData.scrollUp || ({}); downBounds: room.roomData.scrollDown || ({})
        shown: room.roomData.scrollVisible || false; arrowPrefix: "roomScrollArrow"
    }
    RoSourceScrollBar {
        trackBounds: room.roomData.memberTrack || ({}); thumbBounds: room.roomData.memberThumb || ({})
        upBounds: room.roomData.memberUp || ({}); downBounds: room.roomData.memberDown || ({})
        shown: room.roomData.memberScrollVisible || false; arrowPrefix: "roomMemberArrow"
    }
}
