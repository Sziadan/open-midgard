import QtQuick

Item {
    id: eggList
    objectName: "sourcePetEggList"
    property var eggData: ({})
    property real uiScale: 1.0

    x: (eggData.x || 0) * uiScale
    y: (eggData.y || 0) * uiScale
    width: eggData.width || 0
    height: eggData.height || 0
    scale: uiScale
    transformOrigin: Item.TopLeft
    z: (eggData.layer || 0)
    visible: eggData.visible || false
    RoTheme { id: theme }
    RoFrame { anchors.fill: parent; titleLabel: windowCaption }
    RoLabel { id: windowCaption; x: 16; y: 1; width: Math.max(0,parent.width - 32); height: 15; role: "title"; text: eggList.eggData.title || "" }
    RoRowRepeater {
        id: eggRows
        sourceRows: eggList.eggData.rows || []
        delegate: Item {
            required property int rowIndex
            readonly property var modelData: eggRows.rows[rowIndex] ?? ({})
            objectName: "sourcePetEggRow" + modelData.index
            x: 0; y: modelData.y; width: eggList.width; height: 32

            Rectangle {
                x: 5; y: -3; width: parent.width - 24; height: 30
                color: theme.rowSelected
                visible: modelData.selected || false
            }
            Image {
                x: 8; y: 0
                width: modelData.imageWidth || 0; height: modelData.imageHeight || 0
                source: modelData.artwork || ""
                smooth: false
            }
            RoLabel {
                x: 40; y: 0; width: Math.max(0, parent.width - 56); height: 30
                text: modelData.text || ""
                color: theme.ink
                clip: true
                font.family: theme.fontFamily; font.pixelSize: 12
                textFormat: Text.PlainText
                renderType: Text.NativeRendering
            }
        }
    }

    RoSourceScrollBar {
        id: eggScrollBar
        arrowPrefix: "sourcePetEggScrollArrow"
        trackBounds: eggList.eggData.scrollTrack || ({})
        thumbBounds: eggList.eggData.scrollThumb || ({})
        upBounds: eggList.eggData.scrollUp || ({})
        downBounds: eggList.eggData.scrollDown || ({})
        shown: true
    }

    Repeater {
        id: eggButtons
        readonly property var entries: eggList.eggData.buttons || []
        model: entries.length
        delegate: RoNativeButton {
            required property int index
            readonly property var modelData: eggButtons.entries[index] || ({})
            objectName: "sourcePetEggButton" + index
            button: modelData
        }
    }
}
