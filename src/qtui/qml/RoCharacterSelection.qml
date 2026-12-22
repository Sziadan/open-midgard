import QtQuick

RoFrame {
    id: panel
    objectName: "characterSelectPanel"
    showTitle: false
    RoTheme { id: theme }
    readonly property var details: uiState.charSelectSelectedDetails || ({})
    readonly property var fields: details.fields || []
    function value(i) { return fields[i]?.text ?? "" }

    RoCharacterHeader {
        title: "Select Character"
        Row {
            anchors.right: parent.right; anchors.rightMargin: 15; y: 8; spacing: 12
            RoLabel {
                height: 14; role: "title"; font.pixelSize: 11
                text: "Page  " + (uiState.charSelectPage + 1) + " / " + uiState.charSelectPageCount
            }
            Rectangle { width: 1; height: 14; color: theme.sky }
            RoLabel {
                height: 14; role: "title"; font.pixelSize: 11
                text: "Characters  " + (panel.details.characterCount ?? 0) + " / " + (3 * uiState.charSelectPageCount)
            }
        }
    }

    Repeater {
        id: characterSlots
        readonly property var entries: uiState.charSelectSlots || []
        model: entries.length
        delegate: Rectangle {
            id: slot
            required property int index
            readonly property var modelData: characterSlots.entries[index] || ({})
            readonly property bool chosen: !!modelData.selected
            readonly property bool occupied: !!modelData.occupied
            // The native sprite origin is 68 pixels inside the slot hit area.
            x: modelData.x - panel.x + 2; y: modelData.y - panel.y + 3
            width: 132; height: 157; radius: 9
            color: chosen ? theme.focus : theme.buttonBorder
            RoCharacterSky {
                width: parent.width; height: 137
                highlighted: slot.chosen; occupied: slot.occupied
            }
            Rectangle {
                objectName: "createSlot" + slot.modelData.slotNumber
                visible: !slot.occupied
                anchors.horizontalCenter: parent.horizontalCenter; y: 48
                width: 34; height: 34; radius: 17; color: theme.focus; border.color: theme.glint
                RoButtonIcon { symbol: "+"; ink: theme.titleText; extent: 13 }
            }
            Rectangle {
                x: 1; y: 131; width: parent.width - 2; height: 25; radius: 7
                color: slot.chosen ? theme.titleBottom : theme.button
                Rectangle { width: parent.width; height: 8; color: parent.color }
                Rectangle { width: parent.width; height: 2; color: slot.chosen ? theme.glint : theme.divider }
                RoLabel {
                    anchors.fill: parent; anchors.margins: 5; elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    text: slot.occupied ? slot.modelData.name : "Empty slot"
                    font.pixelSize: 12; font.bold: slot.chosen
                    color: slot.chosen ? theme.titleText : slot.occupied ? theme.ink : theme.muted
                }
            }
            Rectangle {
                visible: slot.chosen
                width: 18; height: 18; radius: 9
                x: parent.width - 24; y: 6; color: theme.titleBottom
                border.width: 2; border.color: theme.glint
                Rectangle { x: 4; y: 9; width: 5; height: 2; radius: 1; rotation: 45; color: theme.titleText }
                Rectangle { x: 6; y: 8; width: 9; height: 2; radius: 1; rotation: -48; color: theme.titleText }
            }
        }
    }

    Image {
        anchors.fill: parent; smooth: uiState.smoothSprites; cache: false
        source: panel.visible ? "image://openmidgard/charselectpanel?rev=" + (panel.details.imageRevision || "0")
            + "&quality=" + (panel.details.spriteQuality || 0) : ""
    }
    // Keep reservation badges above the shared sprite image, including on unselected cards.
    Repeater {
        model: characterSlots.entries.length
        delegate: Rectangle {
            required property int index
            readonly property var entry: characterSlots.entries[index] || ({})
            visible: !!entry.deletionQueued
            x: entry.x - panel.x + 8; y: entry.y - panel.y + 9
            width: 98; height: 18; radius: 6
            color: "#992f41"; border.color: "#ffc4af"
            RoLabel {
                anchors.centerIn: parent
                text: "Deletion queued"
                font.pixelSize: 10; font.bold: true; color: "#ffffff"
            }
        }
    }
    Repeater {
        id: pageButtons
        readonly property var entries: uiState.charSelectPageButtons || []
        model: entries.length
        delegate: RoTextButton {
            required property int index
            readonly property var modelData: pageButtons.entries[index] || ({})
            objectName: "characterPage" + modelData.id
            x: modelData.x - panel.x; y: modelData.y - panel.y
            width: modelData.width; height: modelData.height
            visible: !!modelData.visible; radius: 10
            label: modelData.id < 0 ? "<" : ">"
        }
    }

    Rectangle {
        x: 16; y: 210; width: parent.width - 32; height: 90; radius: 7
        color: theme.fieldFill; border.color: theme.divider
        RoLabel {
            anchors.centerIn: parent; visible: !panel.fields.length
            color: theme.muted; text: "Click + or choose Create to start a new character."
        }
        Item {
            anchors.fill: parent; visible: panel.fields.length > 0
            RoLabel {
                x: 14; y: 8; width: 252; text: panel.value(0)
                color: theme.titleTop; font.pixelSize: 16; font.bold: true; elide: Text.ElideRight
            }
            RoLabel {
                x: 14; y: 31; width: 252; text: "Lv. " + panel.value(2) + "   ·   " + panel.value(1)
                color: theme.muted; font.pixelSize: 12; elide: Text.ElideRight
            }
            Repeater {
                model: ["HP", "SP", "EXP"]
                delegate: Item {
                    required property int index
                    required property string modelData
                    x: 14 + index * 80; y: 54; width: index === 2 ? 103 : 76; height: 29
                    Rectangle {
                        width: 3; height: 26; radius: 1
                        color: [theme.hp, theme.sp, theme.experience][index]
                    }
                    RoLabel { x: 8; role: "caption"; text: modelData; font.pixelSize: 10 }
                    RoLabel { x: 8; y: 14; width: parent.width - 8; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; text: panel.value([4,5,3][index]); font.pixelSize: 12; font.bold: true }
                }
            }
            Rectangle { x: 286; y: 10; width: 1; height: 70; color: theme.divider }
            Repeater {
                model: ["STR", "AGI", "VIT", "INT", "DEX", "LUK"]
                delegate: Rectangle {
                    required property int index
                    required property string modelData
                    x: 300 + Math.floor(index / 3) * 119; y: 9 + (index % 3) * 25
                    width: 111; height: 22; radius: 4; color: theme.rowAlt
                    RoLabel { x: 9; anchors.verticalCenter: parent.verticalCenter; text: modelData; color: theme.muted; font.pixelSize: 11 }
                    RoLabel {
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        text: panel.value(index + 6); font.bold: true; color: theme.titleTop
                    }
                }
            }
        }
    }
    RoLabel {
        x: 16; y: 301; width: parent.width - 32; font.pixelSize: 11; color: theme.warning
        text: panel.value(12); elide: Text.ElideRight
    }
    Repeater {
        id: actionButtons
        readonly property var entries: uiState.charSelectActionButtons || []
        model: entries.length
        delegate: RoTextButton {
            required property int index
            readonly property var modelData: actionButtons.entries[index] || ({})
            objectName: "characterAction" + modelData.id
            x: modelData.x - panel.x + 2; y: modelData.y - panel.y
            width: modelData.width - 4; height: modelData.height - 3
            visible: !!modelData.visible
            primary: modelData.id === 118 || modelData.id === 137
            label: modelData.id === 118 ? "Select" : modelData.id === 137 ? "Create" : modelData.label || ""
            labelSize: 11; labelBold: true
        }
    }
}
