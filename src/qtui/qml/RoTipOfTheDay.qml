import QtQuick

Item {
    id: tip
    property var tipData: ({})
    objectName: "sourceTip"
    x: tipData.x || 0; y: tipData.y || 0; width: tipData.width || 0; height: tipData.height || 0
    z: tipData.layer || 0; visible: tipData.visible || false
    RoTheme { id: theme }
    RoFrame { anchors.fill: parent; titleLabel: windowCaption }
    RoLabel {
        id: windowCaption
        objectName: "sourceTipTitle"
        x: 8; y: 1; width: Math.max(0, parent.width - 44); height: theme.titleHeight-2
        text: tip.tipData.title || ""; role: "title"
    }
    Repeater {
        id: tipButtons
        readonly property var entries: tip.tipData.buttons || []
        model: entries.length
        delegate: RoChromeButton {
            required property int index
            readonly property var modelData: tipButtons.entries[index] || ({})
            objectName: "sourceTipButton"+modelData.id
            x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
            label: modelData.label || ""
            titleControl: modelData.y < theme.titleHeight
            labelSize: 10
            pressed: modelData.state === 2
            hovered: modelData.state === 1
        }
    }
    Rectangle {
        id: viewer
        objectName: "sourceTipViewer"
        x: 10; y: 22; width: 260; height: 125; color: theme.fieldFill; clip: true
        Item {
            width: viewer.width-((tip.tipData.scroll || {}).visible?13:0); height: viewer.height; clip: true
            RoRowRepeater {
                id: tipRows
                sourceRows: tip.tipData.rows || []
                delegate: Row {
                    required property int rowIndex
                    required property int index
                    readonly property var modelData: tipRows.rows[rowIndex] ?? ({})
                    objectName: "sourceTipRow"+index
                    x: 3; y: 4+18*index; height: 14
                    RoRowRepeater {
                        id: tipSpans
                        sourceRows: parent.modelData.spans || []
                        delegate: RoLabel {
                            required property int rowIndex
                            readonly property var modelData: tipSpans.rows[rowIndex] ?? ({})
                            width: implicitWidth + (modelData.blankAdvance || 0)
                            text: modelData.text; color: modelData.color; textFormat: Text.PlainText
                            font.family: modelData.fontFamily; font.pixelSize: 12
                        }
                    }
                }
            }
        }
        RoSourceScrollBar {
            objectName: "sourceTipScroll"
            shown: !!(tip.tipData.scroll || {}).visible
            trackBounds: (tip.tipData.scroll || {}).track || ({})
            thumbBounds: (tip.tipData.scroll || {}).thumb || ({})
            upBounds: (tip.tipData.scroll || {}).up || ({})
            downBounds: (tip.tipData.scroll || {}).down || ({})
            arrowPrefix: "sourceTipScrollArrow"
        }
    }
    Item {
        readonly property var check: tip.tipData.check || ({})
        objectName: "sourceTipStartup"
        id: startup
        x: check.x || 0; y: check.y || 0; width: check.width || 0; height: check.height || 0
        RoCheckBox {
            objectName: "sourceTipStartupControl"
            width: Math.max(0, Math.min(startup.width, tip.width - startup.x - 8)); height: parent.height
            checked: startup.check.checked || false
            label: startup.check.label || ""
            labelObjectName: "sourceTipStartupLabel"
            labelVerticalPadding: 2
        }
    }

}
