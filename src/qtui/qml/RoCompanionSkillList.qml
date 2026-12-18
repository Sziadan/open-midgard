import QtQuick

Item {
    id: window
    objectName: "companionSkillsPanel"
    required property var list
    RoTheme { id: theme }
    x: list.x
    y: list.y
    z: list.layer
    width: list.width
    height: list.height

    function skillIcon(skillId) {
        return skillId > 0 ? "image://openmidgard/skill/" + skillId : ""
    }

    RoFrame { anchors.fill: parent; titleLabel: windowCaption }

    RoLabel {
        id: windowCaption
        x: 22
        y: 2
        width: window.width - 70
        text: window.list.title
        color: theme.titleText
        font.family: theme.fontFamily
        font.pixelSize: theme.titleSize
        font.weight: Font.DemiBold
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }

    RoChromeButton {
        x: 3
        y: 3
        width: 11
        height: 11
        titleControl: true
        label: "B"
    }

    RoChromeButton {
        x: window.width - 28
        y: 3
        width: 11
        height: 11
        titleControl: true
        label: "_"
    }

    RoChromeButton {
        x: window.width - 14
        y: 3
        width: 11
        height: 11
        titleControl: true
        label: "X"
    }

    Repeater {
        id: skillRows
        readonly property var entries: window.list.rows || []
        model: entries.length
        delegate: Item {
            id: row
            required property int index
            readonly property var modelData: skillRows.entries[index] || ({})
            x: 2
            y: modelData.y
            width: window.width - 20
            height: 32
            Rectangle {
                visible: row.modelData.selected
                x: 16
                width: parent.width - 18
                height: parent.height
                radius: 3
                color: theme.rowSelected
            }
            Image {
                id: skillIcon
                x: 40
                y: 4
                width: 24
                height: 24
                source: window.skillIcon(row.modelData.skillId || 0)
                smooth: false
            }
            Rectangle {
                visible: skillIcon.status !== Image.Ready
                x: 40
                y: 4
                width: 24
                height: 24
                radius: 3
                color: theme.rowAlt
                border.width: 1
                border.color: theme.buttonBorder
            }
            RoLabel {
                x: 108
                y: 4
                width: parent.width - 120
                text: row.modelData.name
                elide: Text.ElideRight
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 12
                textFormat: Text.PlainText
            }
            RoLabel {
                x: row.modelData.levelSelectable ? 128 : 108
                y: 17
                text: row.modelData.levelSelectable ? row.modelData.useLevel + " / " + row.modelData.level : "Lv " + row.modelData.level
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 11
            }
            RoLabel {
                x: 207
                y: 17
                text: "SP " + row.modelData.spCost
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 11
            }
            // Match the native level controls at x=112 and x=192, below the skill name.
            Repeater {
                model: row.modelData.levelSelectable ? 2 : 0
                delegate: Item {
                    required property int index
                    x: 110 + index * 80; y: 17; width: 14; height: 15
                    RoButtonIcon { symbol: parent.index ? "+" : "-"; ink: theme.ink; extent: 8 }
                }
            }
            Rectangle {
                visible: row.modelData.upgradeVisible
                x: row.modelData.upgradeX - 2
                y: row.modelData.upgradeY
                width: row.modelData.upgradeSize
                height: width
                radius: 3
                color: theme.button
                border.width: 1
                border.color: theme.buttonBorder
                RoButtonIcon { symbol: "+"; ink: theme.ink }
            }
        }
    }

    RoScrollColumn {
        z: 2
        visible: window.list.scrollHeight > 0
        x: window.width - 15
        y: 14
        width: 15
        height: Math.max(0, window.height - 38)
        buttonSize: 15
        thumbY: window.list.scrollY - y
        thumbHeight: window.list.scrollHeight
    }

    RoLabel {
        x: 16
        y: window.height - 18
        width: window.width - 32
        text: window.list.footer
        color: theme.muted
        font.family: theme.fontFamily
        font.pixelSize: 11
        elide: Text.ElideRight
    }
}
