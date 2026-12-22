import QtQuick

RoFrame {
    id: panel
    required property var forge
    required property int hoveredAction
    required property int pressedAction
    required property bool smoothIcons
    readonly property var gear: forge.gear || ({})
    readonly property bool risk: gear.chance < 100 && gear.level < 10
    readonly property int steps: risk ? 1 : Math.max(1, (gear.safe || 0) - (gear.level || 0))
    function amount(n) { return Number(n || 0).toLocaleString(Qt.locale("en_US"), "f", 0) }
    showTitle: false
    RoTheme { id: theme }
    RoCharacterHeader { title: "Blacksmith" }
    RoLabel {
        x: 256; y: 1; width: 270; height: 31
        horizontalAlignment: Text.AlignRight; verticalAlignment: Text.AlignVCenter
        text: panel.amount(forge.zeny) + " Zeny"; color: "#fff2be"; font.bold: true
    }
    RoLabel { x: 14; y: 45; text: "Equipped gear"; color: theme.focus; font.bold: true }
    RoLabel {
        x: 174; y: 41; width: 58; height: 24
        text: forge.page || ""; role: "caption"
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
    }
    RoLabel {
        visible: !!forge.empty; x: 14; y: 99; width: 236
        text: "No refinable gear equipped."; color: theme.muted
        horizontalAlignment: Text.AlignHCenter
    }
    Rectangle {
        x: 266; y: 43; width: 290; height: 301; radius: 9
        color: "white"; border.color: theme.buttonBorder
        RoLabel {
            visible: !panel.gear.item
            anchors.centerIn: parent; width: parent.width - 36
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
            text: forge.empty ? "Equip a refinable weapon or piece of armor, then visit the blacksmith again." : "Select another item to continue."
            color: theme.muted
        }
        Item {
            anchors.fill: parent; visible: !!panel.gear.item
            Rectangle {
                x: 14; y: 13; width: 52; height: 52; radius: 10
                gradient: Gradient {
                    GradientStop { position: 0; color: "#c5e5ff" }
                    GradientStop { position: 1; color: "#f0f6ff" }
                }
                Image {
                    anchors.centerIn: parent; width: 38; height: 38
                    smooth: panel.smoothIcons; fillMode: Image.PreserveAspectFit
                    source: panel.gear.item ? "image://openmidgard/item/" + panel.gear.item : ""
                }
            }
            RoLabel {
                x: 76; y: 11; width: 203; height: 39; verticalAlignment: Text.AlignVCenter
                text: panel.gear.name || ""; font.pixelSize: 14; font.bold: true
                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            }
            RoLabel {
                x: 76; y: 49; color: theme.focus; font.bold: true
                text: "Refine +" + (panel.gear.level || 0) + "    ·    Safe to +" + (panel.gear.safe || 0)
            }
            Row {
                x: 15; y: 77; spacing: 3
                Repeater {
                    model: 10
                    Rectangle {
                        required property int index
                        width: 23; height: 20; radius: 4
                        color: index < panel.gear.level ? theme.focus : index < panel.gear.safe ? "#d9f3eb" : "#f9e8e5"
                        RoLabel {
                            anchors.centerIn: parent; font.pixelSize: 11; font.bold: true
                            color: index < panel.gear.level ? "white" : index < panel.gear.safe ? "#207561" : "#a25b56"
                            text: parent.index + 1
                        }
                    }
                }
            }
            Rectangle {
                x: 14; y: 109; width: 262; height: 49; radius: 6
                color: panel.risk ? "#ffebe9" : "#e4f6f0"
                RoLabel {
                    anchors.centerIn: parent; width: parent.width - 12
                    font.bold: true; color: panel.risk ? theme.danger : "#206554"
                    horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
                    text: panel.gear.level >= 10 ? "Maximum refine level reached"
                        : panel.risk ? (forge.confirming ? "Confirm +" + (panel.gear.level+1) + " attempt?" : panel.gear.chance + "% success chance")
                            + "\nFailure destroys this item and its cards."
                        : "Guaranteed upgrade  ·  100% success"
                }
            }
            Item {
                visible: panel.gear.level < 10; anchors.fill: parent
                Image {
                    x: 14; y: 165; width: 26; height: 26; smooth: panel.smoothIcons
                    source: panel.gear.ore ? "image://openmidgard/item/" + panel.gear.ore : ""
                }
                RoLabel {
                    x: 46; y: 169; width: 145; text: panel.gear.material || ""
                    font.bold: true; elide: Text.ElideRight
                }
                RoLabel {
                    x: 187; y: 169; width: 88; horizontalAlignment: Text.AlignRight
                    text: panel.amount(panel.gear.owned) + " owned"
                    color: panel.gear.owned ? theme.muted : theme.danger
                }
                Repeater {
                    model: panel.steps > 1 ? 2 : 1
                    delegate: Item {
                        required property int index
                        readonly property int count: index ? panel.steps : 1
                        x: 14; y: 196 + index*24; width: 262; height: 23
                        RoLabel {
                            text: index ? "To safe limit" : "One level"
                            font.pixelSize: 12; color: theme.muted
                        }
                        RoLabel {
                            width: parent.width; horizontalAlignment: Text.AlignRight
                            text: parent.count + " ore  ·  " + panel.amount(parent.count*panel.gear.price) + " Zeny"
                            font.pixelSize: 12
                            color: parent.count > panel.gear.owned || parent.count*panel.gear.price > forge.zeny ? theme.danger : theme.ink
                        }
                    }
                }
                RoLabel {
                    x: 14; y: 219; visible: panel.risk; color: theme.danger
                    text: (100 - (panel.gear.chance || 0)) + "% chance of breakage"
                }
            }
        }
    }
    Rectangle { x: 12; y: 351; width: 544; height: 1; color: theme.buttonBorder }
    RoLabel {
        x: 14; y: 355; width: 446; height: 37; verticalAlignment: Text.AlignVCenter
        text: forge.busy ? "Waiting for the blacksmith…" : forge.message || ""
        color: forge.busy || !forge.result ? theme.muted : forge.result === 1 ? "#206554" : theme.danger
        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
    }
    Repeater {
        id: controls
        readonly property var entries: forge.controls || []
        model: entries.length
        delegate: RoTextButton {
            required property int index
            readonly property var entry: controls.entries[index] || ({})
            readonly property var row: entry.gear || ({})
            x: entry.rect?.x ?? 0; y: entry.rect?.y ?? 0
            width: entry.rect?.width ?? 0; height: entry.rect?.height ?? 0
            label: entry.label || ""; enabled: !!entry.enabled && !forge.busy
            hovered: panel.hoveredAction === entry.action
            pressed: panel.pressedAction === entry.action
            primary: !!entry.primary && (enabled || !!row.item)
            Rectangle {
                anchors.fill: parent; radius: theme.buttonRadius
                visible: entry.action === 6
                color: parent.pressed ? "#912034" : parent.hovered ? "#d34054" : theme.danger
                RoLabel { anchors.centerIn: parent; text: entry.label || ""; color: "white"; font.bold: true }
            }
            Image {
                x: 8; y: 9; width: 32; height: 32; smooth: panel.smoothIcons
                source: row.item ? "image://openmidgard/item/" + row.item : ""
            }
            RoLabel {
                x: 48; y: 6; width: 187; text: row.name || ""; elide: Text.ElideRight
                color: parent.primary ? "white" : theme.ink; font.bold: true
            }
            RoLabel {
                x: 48; y: 26; width: 188; role: "caption"
                text: row.item ? row.place + "   ·   +" + row.level : ""
                color: parent.primary ? "#dbeeff" : theme.muted
            }
        }
    }
}
