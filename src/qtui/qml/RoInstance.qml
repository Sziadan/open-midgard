import QtQuick

Item {
    id: window
    objectName: "memorialDungeonWindow"
    required property var dungeon
    visible: dungeon.title !== undefined
    x: dungeon.x || 0
    y: dungeon.y || 0
    z: dungeon.layer || 0
    width: dungeon.width || 0
    height: dungeon.height || 0
    RoTheme { id: theme }
    RoFrame { anchors.fill: parent; titleLabel: windowCaption }
    RoLabel { id: windowCaption; x: 8; y: 1; width: Math.max(0,parent.width - 30); height: 15; role: "title"; elide: Text.ElideRight; text: window.dungeon.title || "" }
    RoChromeButton { x: parent.width-18; y: 2; width: 18; height: 15; label: "X"; titleControl: true }
    Column {
        x: 8
        y: 25
        width: parent.width - 16
        spacing: 5
        RoLabel {
            width: parent.width
            text: window.dungeon.status || ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: 12
        }
        RoRowRepeater {
            id: instanceLines
            sourceRows: window.dungeon.details || []
            delegate: RoLabel {
                required property int rowIndex
                readonly property string modelData: instanceLines.rows[rowIndex] ?? ""
                width: parent.width
                text: modelData
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                font.pixelSize: 12
            }
        }
    }
}
