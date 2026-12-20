import QtQuick
import QtQuick.Shapes

RoFrame {
    id: panel
    property var info: ({})
    property bool mini: false
    property string heading: "Equipment"
    property int inspectedHover: -1
    readonly property bool compact: info.compact || false
    property string previewSource: ""
    RoTheme { id: theme }

    showTitle: mini || compact
    titleLabel: caption
    ornamentMargin: compact && !mini ? 30 : 14
    readonly property var gear: info.slots || []
    // Keep card shells across close/reopen and mini mode. Clear images,
    // labels and test IDs when a slot is unbound (including character changes).
    property int cardCount: 0
    onGearChanged: cardCount = Math.max(cardCount, gear.length)
    readonly property var blankCard: ({
        cardX: 0, cardY: 0, cardWidth: 0, cardHeight: 0,
        x: 0, y: 0, width: 0, height: 0, nameX: 0, nameY: 0,
        nameWidth: 0, nameHeight: 0, slotName: "", occupied: false
    })
    readonly property var hoveredSlot: inspectedHover >= 0 ? gear[inspectedHover] : gear.find(slot => slot.hovered)
    readonly property bool hasAction: (info.systemButtons || []).some(b => b.id === 138 && b.visible)
    readonly property string ring: "M8 6 L10 3 H14 L16 6 L12 10 Z M8 8 A7 7 0 1 0 16 8"
    // 24px outlines in equipmentLayout::labels order.
    readonly property var outlines: [
        "M3 6 L8 11 L12 4 L16 11 L21 6 L19 18 H5 Z M5 15 H19",
        "M4 5 Q12 9 20 5 V11 Q12 18 4 11 Z M5 12 L3 20 L8 18 L10 14 M8 10 Q12 12 16 10",
        "M8 5 Q12 2 16 5 L21 20 Q12 16 3 20 Z M8 5 Q12 10 16 5 M10 11 L9 16",
        ring,
        "M3 11 L5 6 M21 11 L19 6 M10 12 Q12 10 14 12 M3 11 H10 V14 A3.5 3.5 0 0 1 3 14 Z M14 11 H21 V14 A3.5 3.5 0 0 1 14 14 Z",
        "M9 4 Q12 10 15 4 L21 8 L18 12 L16 11 V20 H8 V11 L6 12 L3 8 Z M8 16 H16",
        "M4 6 L12 3 L20 6 V11 Q20 17 12 21 Q4 17 4 11 Z M12 7 V17 M8 11 H16",
        "M5 4 H15 L13 13 Q21 14 20 20 H5 L7 8 Z M6 8 H14 M6 17 H19",
        ring,
        "M8 13 L16 4 L21 3 L20 8 L11 16 Z M5 11 L13 19 M4 20 L9 15 M3 19 L5 21",
        "M4 20 L20 4 M13 6 L20 4 L18 11 M9 15 V19 L5 21 M9 15 H5 L3 19"
    ]

    RoCharacterHeader { visible: !panel.showTitle; title: panel.heading }
    RoLabel {
        id: caption
        visible: panel.showTitle
        x: 8; y: 1; height: 15; width: parent.width - 80; elide: Text.ElideRight; text: panel.heading
        font.pixelSize: theme.titleSize; font.bold: true; color: theme.titleText
    }
    Item {
        anchors.fill: parent; visible: !panel.mini
        Rectangle {
            objectName: "equipmentPreview"
            x: panel.info.previewX || 0; y: panel.info.previewY || 0
            width: panel.info.previewWidth || 0
            height: (panel.info.previewHeight || 0) + (panel.hasAction ? 0 : 30)
            radius: 8; color: "transparent"
            RoCharacterSky {
                width: parent.width; height: Math.max(5, parent.height)
                clip: true
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    // The sprite's ground line is 1/8 above its fitted bottom.
                    anchors.bottomMargin: Math.round(parent.height - parent.groundY - paintedHeight / 8)
                    // Reserve space for wide headgear at a constant sprite
                    // scale. Item names can change the panel's height.
                    // Preserve the usual bare-headed scale on the larger canvas.
                    height: panel.compact ? 216 : 282
                    width: height * 160 / 192
                    source: panel.visible && !panel.mini ? panel.previewSource : ""
                    fillMode: Image.PreserveAspectFit; verticalAlignment: Image.AlignBottom
                    smooth: uiState.smoothSprites; cache: false
                }
            }
            Rectangle {
                anchors.fill: parent; radius: parent.radius; color: "transparent"
                border.width: 2; border.color: theme.titleTop
            }
            Rectangle {
                visible: panel.compact && !!panel.hoveredSlot
                anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width; height: 19; radius: 6; color: theme.titleTop
                RoLabel {
                    anchors.centerIn: parent
                    font.pixelSize: 11; font.weight: Font.DemiBold
                    color: theme.glint
                    text: panel.hoveredSlot ? panel.hoveredSlot.slotName : ""
                }
            }
        }
        Repeater {
            model: Math.max(panel.cardCount, panel.gear.length)
            delegate: Rectangle {
                id: card
                required property int index
                readonly property bool inUse: index < panel.gear.length
                readonly property var modelData: panel.gear[index] || panel.blankCard
                readonly property bool highlighted: modelData.hovered === true || panel.inspectedHover === index
                visible: inUse
                objectName: inUse ? "equipmentCard" + index : ""
                x: modelData.cardX - panel.x; y: modelData.cardY - panel.y
                width: modelData.cardWidth; height: modelData.cardHeight
                radius: theme.buttonRadius
                color: card.highlighted ? theme.rowHover : modelData.occupied ? theme.fieldFill : theme.rowAlt
                border.width: 1
                border.color: card.highlighted ? theme.focus : modelData.occupied ? theme.buttonBorder : theme.divider
                Rectangle {
                    objectName: card.inUse ? "equipmentIcon" + index : ""
                    x: modelData.x - modelData.cardX; y: modelData.y - modelData.cardY
                    width: modelData.width; height: modelData.height
                    radius: theme.buttonRadius
                    color: panel.compact || !modelData.occupied ? "transparent" : theme.rowSelected
                    Image {
                        anchors.centerIn: parent
                        width: 28; height: 28; smooth: uiState.smoothSprites
                        fillMode: Image.PreserveAspectFit
                        source: modelData.occupied && modelData.itemId > 0
                            ? "image://openmidgard/item/" + modelData.itemId : ""
                    }
                    Loader {
                        active: card.inUse && !modelData.occupied
                        width: 24; height: 24; anchors.centerIn: parent
                        sourceComponent: Shape {
                            ShapePath {
                                strokeColor: card.highlighted ? theme.focus : theme.equipmentLink
                                strokeWidth: 1.6; fillColor: "transparent"
                                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                PathSvg { path: panel.outlines[index] }
                            }
                        }
                    }
                }
                RoLabel {
                    x: modelData.nameX - modelData.cardX; y: 5
                    visible: !panel.compact
                    width: modelData.nameWidth; height: 14
                    text: modelData.slotName
                    textFormat: Text.PlainText
                    color: theme.titleTop
                    font.family: theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
                }
                RoLabel {
                    objectName: card.inUse ? "equipmentName" + index : ""
                    visible: !panel.compact
                    x: modelData.nameX - modelData.cardX
                    y: modelData.nameY - modelData.cardY
                    width: modelData.nameWidth; height: modelData.nameHeight
                    text: modelData.occupied ? modelData.label : "Empty"
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: modelData.occupied ? theme.ink : theme.muted
                    font.family: theme.fontFamily; font.pixelSize: 11
                    verticalAlignment: Text.AlignTop
                }
            }
        }
    }
    Repeater {
        id: gearButtons
        readonly property var entries: panel.info.systemButtons || []
        model: entries.length
        delegate: RoChromeButton {
            required property int index
            readonly property var modelData: gearButtons.entries[index] || ({})
            objectName: modelData.id === 138 ? "equipmentRemoveOption"
                       : modelData.id === 146 ? "equipmentVisibility" : ""
            z: 1
            x: modelData.x - panel.x; y: modelData.y - panel.y
            width: modelData.width; height: modelData.height
            visible: modelData.visible; label: modelData.label
            icon: modelData.icon || ""
            titleControl: modelData.id !== 138 && modelData.id !== 146
            labelSize: 11
            Shape {
                visible: modelData.id === 146
                x: 8; anchors.verticalCenter: parent.verticalCenter; width: 14; height: 14
                ShapePath {
                    strokeColor: theme.titleTop; strokeWidth: 1.4; fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    PathSvg {
                        path: panel.info.publicGear ? "M1 7 Q7 -2 13 7 Q7 16 1 7 Z M5 7 A2 2 0 1 0 9 7 A2 2 0 1 0 5 7"
                            : "M3 6 H11 V13 H3 Z M4 6 V4 A3 3 0 0 1 10 4 V6 M7 8 V11"
                    }
                }
            }
        }
    }
}
