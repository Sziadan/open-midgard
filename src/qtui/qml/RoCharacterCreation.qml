import QtQuick

RoFrame {
    id: panel
    RoTheme { id: theme }
    readonly property var stats: uiState.makeCharStats || []
    readonly property var names: ["Strength", "Agility", "Vitality", "Intelligence", "Dexterity", "Luck"]
    readonly property var opposite: [3, 5, 4, 0, 2, 1]
    readonly property int pressedId: (uiState.makeCharButtons.find(b => b.pressed) || {}).id || 0
    readonly property int raised: pressedId >= 139 && pressedId <= 144 ? pressedId - 139 : -1
    showTitle: false
    RoCharacterHeader { title: "Create Character" }

    Rectangle {
        x: 10; y: 44; width: 166; height: 229
        radius: 9; color: theme.focus
        RoCharacterSky { width: parent.width; height: 201 }
        RoLabel {
            anchors.horizontalCenter: parent.horizontalCenter; y: 7
            color: theme.titleTop; font.bold: true
            text: "Hair style  " + uiState.makeCharHairIndex + " / 25"
        }
        Rectangle {
            x: 1; y: 190; width: parent.width - 2; height: 38; radius: 7
            color: theme.titleBottom
            Rectangle { width: parent.width; height: 8; color: parent.color }
            Rectangle { width: parent.width; height: 2; color: theme.glint }
        }
    }
    // Only the animated character layers come from the game image provider.
    Image {
        anchors.fill: parent; smooth: uiState.smoothSprites; cache: false
        source: panel.visible ? "image://openmidgard/makecharpanel?rev="
            + (uiState.makeCharPanelData.imageRevision || 0) + "&hair="
            + uiState.makeCharHairIndex + "&color=" + uiState.makeCharHairColor
            + "&quality=" + (uiState.makeCharPanelData.spriteQuality || 0) : ""
    }
    RoLabel {
        x: 21; y: 244; height: 18; verticalAlignment: Text.AlignVCenter
        text: "Name"; role: "title"; font.pixelSize: 11
    }
    RoField {
        x: 62; y: 244; width: 100; height: 18
        editing: uiState.makeCharNameFocused
        RoFieldText {
            objectName: "creationName"
            caretName: "creationNameCaret"
            text: uiState.makeCharName
            caretIndex: uiState.makeCharPanelData.nameCursor ?? text.length
        }
    }

    // Clockwise from the top. Opposite vertices share ten points.
    Canvas {
        id: radar
        objectName: "creationRadar"
        x: 126; y: -5; width: 320; height: 320; scale: 0.5
        readonly property var values: panel.stats
        readonly property var axes: [0, 2, 5, 3, 4, 1]
        onValuesChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.clearRect(0, 0, width, height)
            if (values.length !== 6) return
            c.save()
            c.translate(width / 2, height / 2)
            c.scale(2, 2)
            function vertex(i, level) {
                const angle = i * Math.PI / 3
                const r = 76 * level / 9
                return [Math.sin(angle) * r, -Math.cos(angle) * r]
            }
            function polygon(level, ink, fill, line) {
                c.beginPath()
                for (let i = 0; i < 6; ++i) {
                    const p = vertex(i, level || values[axes[i]])
                    if (i === 0) c.moveTo(p[0], p[1])
                    else c.lineTo(p[0], p[1])
                }
                c.closePath()
                if (fill) { c.fillStyle = fill; c.fill() }
                c.lineWidth = line; c.strokeStyle = ink; c.stroke()
            }
            polygon(9, theme.bodyBorder, theme.fieldFill, 1.3)
            polygon(6, theme.divider, null, 1)
            polygon(3, theme.divider, null, 1)
            for (let i = 0; i < 6; ++i) {
                const p = vertex(i, 9)
                c.beginPath(); c.moveTo(0, 0); c.lineTo(p[0], p[1])
                c.strokeStyle = theme.buttonBorder; c.stroke()
            }
            c.globalAlpha = 0.75
            polygon(0, theme.focus, theme.sky, 1.8)
            c.globalAlpha = 1
            for (let i = 0; i < 6; ++i) {
                const p = vertex(i, values[axes[i]])
                c.beginPath(); c.arc(p[0], p[1], 3, 0, Math.PI * 2)
                c.fillStyle = theme.glint; c.fill()
                c.lineWidth = 1.5; c.strokeStyle = theme.focus; c.stroke()
            }
            c.restore()
        }
    }

    Rectangle {
        x: 396; y: 44; width: 170; height: 229
        radius: theme.radius; color: theme.fieldFill; border.color: theme.buttonBorder
        RoLabel {
            x: 12; y: 7; text: "Starting stats"; color: theme.titleTop
            font.pixelSize: 13; font.bold: true
        }
        Repeater {
            id: statFields
            readonly property var entries: uiState.makeCharStatFields || []
            model: entries.length
            Rectangle {
                required property int index
                readonly property var modelData: statFields.entries[index] ?? ({})
                x: 8; y: 31 + 27 * index; width: 154; height: 24; radius: theme.buttonRadius
                color: panel.raised === index ? theme.rowSelected
                    : panel.raised >= 0 && panel.opposite[panel.raised] === index ? theme.buttonPressed
                    : theme.rowAlt
                RoLabel {
                    x: 6; anchors.verticalCenter: parent.verticalCenter
                    text: modelData.label; color: theme.titleTop; font.weight: Font.DemiBold
                }
                RoLabel {
                    x: 39; anchors.verticalCenter: parent.verticalCenter
                    text: panel.names[index]; role: "caption"
                }
                RoLabel {
                    objectName: "creationValue" + index
                    anchors.right: parent.right; anchors.rightMargin: 9
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.value; font.bold: true; font.pixelSize: 13; color: theme.focus
                }
            }
        }
        Rectangle { x: 10; y: 196; width: 150; height: 1; color: theme.divider }
        RoLabel {
            x: 10; y: 202; role: "caption"; text: "Range per stat"
        }
        RoLabel {
            anchors.right: parent.right; anchors.rightMargin: 14; y: 201
            text: "1 – 9"; color: theme.titleTop; font.weight: Font.DemiBold
        }
    }
    RoLabel {
        anchors.horizontalCenter: parent.horizontalCenter; y: 280; color: theme.muted
        text: "Press + to move one point from the opposite stat. Each pair totals 10."
    }
    Rectangle { x: 10; y: 302; width: parent.width - 20; height: 1; color: theme.divider }
    RoLabel {
        x: 16; y: 308; height: 26; verticalAlignment: Text.AlignVCenter
        text: "STR ↔ INT       AGI ↔ LUK       VIT ↔ DEX"
        color: theme.titleTop; font.weight: Font.DemiBold
    }
    Repeater {
        id: creationButtons
        readonly property var entries: uiState.makeCharButtons || []
        model: entries.length
        RoTextButton {
            required property int index
            readonly property var modelData: creationButtons.entries[index] || ({})
            readonly property int action: modelData.id
            readonly property bool hairArrow: action === 160 || action === 161
            readonly property bool stat: action >= 139 && action <= 144
            objectName: "creationButton" + action
            x: modelData.x - panel.x; y: modelData.y - panel.y
            width: modelData.width; height: modelData.height
            radius: hairArrow ? 10 : theme.buttonRadius
            primary: action === 118 || action === 213
            enabled: !stat || panel.stats[action - 139] < 9
            pressed: !!modelData.pressed
            label: action === 213 ? modelData.label + "  " + (uiState.makeCharHairColor + 1) + "/9"
                : modelData.label
            labelSize: 11
            labelBold: stat || primary
        }
    }
}
