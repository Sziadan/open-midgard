import QtQuick

RoFrame {
    id: panel
    objectName: "optionsPanel"
    RoTheme { id: theme }
    readonly property var dataModel: uiState.optionData || ({})
    readonly property bool collapsed: !!dataModel.collapsed
    readonly property int tab: dataModel.activeTab ?? 0
    x: uiState.optionX; y: uiState.optionY
    width: uiState.optionWidth; height: uiState.optionHeight
    visible: uiState.optionVisible
    z: 90
    showTitle: collapsed
    titleLabel: caption
    RoLabel { id: caption; x: 10; y: 1; height: 15; role: "title"; text: "Options"; visible: panel.collapsed }
    RoCharacterHeader { title: "Options"; visible: !panel.collapsed }

    // Dragging republishes absolute coordinates. Use counts as models so
    // position changes move the painted icons without replacing their canvases.
    Repeater {
        id: titleButtons
        readonly property var entries: panel.dataModel.systemButtons || []
        model: entries.length

        delegate: RoChromeButton {
            required property int index
            readonly property var control: titleButtons.entries[index] || ({})
            x: (control.x || 0) - uiState.optionX
            y: (control.y || 0) - uiState.optionY
            width: control.width || 0
            height: control.height || 0
            visible: control.visible || false
            label: control.label || ""
            labelSize: 8
        }
    }

    component Section: Rectangle {
        id: section
        property string title
        property string glyph
        x: 8; width: parent.width - 16; radius: 8
        color: theme.button
        border.color: theme.divider
        RoBasicMenuIcon {
            x: 10; y: 10; width: 17; height: 17
            icon: section.glyph; ink: theme.focus; paper: section.color
        }
        RoLabel {
            x: 34; y: 9; height: 18; verticalAlignment: Text.AlignVCenter
            text: section.title; color: theme.titleTop; font.bold: true; font.pixelSize: 13
        }
    }

    Rectangle {
        id: body
        x: (panel.dataModel.contentX || 0) - panel.x
        y: (panel.dataModel.contentY || 0) - panel.y
        width: panel.dataModel.contentWidth || 0
        height: panel.dataModel.contentHeight || 0
        color: theme.fieldFill; border.color: theme.bodyBorder
        visible: !panel.collapsed
        Item {
            anchors.fill: parent
            visible: panel.tab === 1
            id: graphicsTabs
            readonly property int page: panel.dataModel.graphicsPage || 0
            readonly property int pages: panel.dataModel.vulkan ? 4 : 3
            Rectangle {
                x: 6; y: 6; height: 24; width: parent.width - 12
                color: theme.rowAlt; radius: 6
                Repeater {
                    model: graphicsTabs.pages
                    Rectangle {
                        required property int index
                        readonly property bool chosen: graphicsTabs.page === index
                        width: Math.floor(parent.width / graphicsTabs.pages)
                        height: 24; x: index * width
                        radius: 6; color: chosen ? theme.titleBottom : "transparent"
                        RoLabel {
                            anchors.centerIn: parent
                            text: ["Display", "Quality", "Effects", "Colors"][index]
                            color: parent.chosen ? theme.titleText : theme.muted
                            font.bold: parent.chosen; font.pixelSize: 11
                        }
                    }
                }
            }
            RoLabel {
                x: 10; width: parent.width - 20; height: 43
                y: parent.height - 70
                verticalAlignment: Text.AlignVCenter
                font.pixelSize: 10; wrapMode: Text.WordWrap
                color: theme.muted
                text: panel.dataModel.graphicsHelp || [
                    "Some display changes require a restart.",
                    "Map textures follow sprite settings unless overridden.",
                    "Hover over an effect for details.",
                    "Color adjustments affect the world and leave the interface unchanged."
                ][parent.page]
            }
            RoTextButton {
                x: 8; y: parent.height - 22; width: 110; height: 18
                visible: parent.page > 0
                label: "Reset page"; labelSize: 10
            }
        }
        Section {
            visible: panel.tab === 0
            y: 10; height: 164; title: "Combat & targeting"; glyph: "skill"
            Repeater {
                model: 3
                Rectangle {
                    required property int index
                    x: 10; y: 58 + index * 32; width: parent.width - 20; height: 1
                    color: theme.divider
                }
            }
        }
        Section {
            visible: panel.tab === 0
            y: 185; height: 127; title: "Interface"; glyph: "option"
            RoLabel { x: 12; y: 36; text: "UI scale"; color: theme.muted }
            RoLabel {
                x: 12; y: 96; role: "caption"
                text: panel.dataModel.applyButton?.visible ? "Apply to resize the UI." : "Adjust the size of windows and text."
            }
        }
        Repeater {
            model: panel.tab === 2 ? ["Background music", "Sound effects"] : []
            Section {
                required property int index
                required property string modelData
                y: 16 + index * 126; height: 110
                title: modelData; glyph: index ? "sound" : "music"
                RoLabel { x: 12; y: 39; role: "caption"; text: "Volume" }
            }
        }
    }

    Repeater {
        model: uiState.optionData.tabs || []

        delegate: RoTabButton {
            required property var modelData
            x: modelData.x - uiState.optionX
            y: modelData.y - uiState.optionY
            width: modelData.width
            height: modelData.height
            visible: !(uiState.optionData.collapsed || false)
            selected: modelData.active
            join: Math.max(0, uiState.optionData.contentY - modelData.y - height + 1)
            label: modelData.label
        }
    }

    Repeater {
        model: panel.dataModel.toggles || []
        RoCheckBox {
            required property var modelData
            x: modelData.x - panel.x; y: modelData.y - panel.y
            width: panel.tab === 0 ? body.width - 32 : 60
            height: modelData.height
            visible: !panel.collapsed
            checked: !!modelData.checked
            label: modelData.label
        }
    }
    Repeater {
        model: panel.dataModel.sliders || []
        Item {
            required property var modelData
            x: modelData.x - panel.x; y: modelData.y - panel.y
            width: modelData.width; height: modelData.height
            visible: !panel.collapsed
            RoSlider {
                anchors.fill: parent
                minimum: modelData.minValue; maximum: modelData.maxValue
                value: modelData.value
            }
            RoLabel {
                x: parent.width + 4; width: 44; height: parent.height
                horizontalAlignment: Text.AlignRight; verticalAlignment: Text.AlignVCenter
                text: modelData.valueText || Math.round(100 * modelData.value / modelData.maxValue) + "%"
                color: theme.focus; font.bold: true; font.pixelSize: 11
            }
        }
    }
    Repeater {
        id: graphicsControls
        readonly property var entries: panel.dataModel.graphicsRows || []
        model: entries.length
        delegate: Rectangle {
            id: row
            required property int index
            readonly property var setting: graphicsControls.entries[index] || ({})
            readonly property bool dropdown: setting.prevWidth === 0
            x: setting.x - panel.x; y: setting.y - panel.y
            width: setting.width; height: setting.height
            radius: 4; visible: !panel.collapsed
            color: index % 2 ? theme.fieldFill : theme.button
            Row {
                visible: !!row.setting.section
                x: 5; y: -19; spacing: 6
                Rectangle { y: 5; width: 6; height: 6; rotation: 45; color: theme.gold }
                RoLabel { text: row.setting.section || ""; color: theme.titleTop; font.bold: true; font.pixelSize: 11 }
            }
            RoLabel {
                x: 5; height: parent.height; width: 114
                text: row.setting.label; font.pixelSize: 11
                verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
            }
            RoLabel {
                visible: !row.dropdown
                x: 120; width: Math.max(0, prev.x - x - 3); height: parent.height
                text: row.setting.value; color: theme.titleTop; font.pixelSize: 11
                verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
                fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9
            }
            RoChromeButton {
                id: prev
                visible: !row.dropdown
                x: row.setting.prevX - row.setting.x; y: row.setting.prevY - row.setting.y
                width: row.setting.prevWidth; height: row.setting.prevHeight
                label: "<"
            }
            RoDropDown {
                objectName: row.dropdown ? "groundPromptSkinField" : ""
                visible: row.dropdown
                x: row.setting.nextX - row.setting.x; y: row.setting.nextY - row.setting.y
                width: row.setting.nextWidth; height: row.setting.nextHeight
                label: row.setting.value; open: !!panel.dataModel.sourceCombo
            }
            RoChromeButton {
                visible: !row.dropdown
                x: row.setting.nextX - row.setting.x; y: row.setting.nextY - row.setting.y
                width: row.setting.nextWidth; height: row.setting.nextHeight
                label: ">"
            }
        }
    }

    Item {
        id: keybindingPanel
        x: (uiState.optionData.contentX || 0) - uiState.optionX
        y: (uiState.optionData.contentY || 0) - uiState.optionY
        width: uiState.optionData.contentWidth || 0
        height: uiState.optionData.contentHeight || 0
        visible: !(uiState.optionData.collapsed || false) && uiState.optionData.activeTab === 3

        RoLabel {
            x: 12; y: 10
            text: "Shortcut keys"
            color: theme.titleTop
            font.family: "Georgia"
            font.pixelSize: 15
            font.bold: true
        }
        RoLabel {
            x: 12; y: 29
            text: "Choose a bar, then select a key to change."
            color: theme.muted
            font.family: theme.fontFamily
            font.pixelSize: 10
        }
        Rectangle {
            x: 12; y: 45
            width: parent.width - 24; height: 32
            radius: 6
            color: theme.rowAlt
        }
        Repeater {
            model: 3
            delegate: Rectangle {
                required property int index
                x: 12 + index * Math.floor((keybindingPanel.width - 24) / 3)
                y: 45
                width: Math.floor((keybindingPanel.width - 24) / 3)
                height: 32
                radius: 6
                color: uiState.optionData.keybindingBar === index ? theme.titleBottom : "transparent"
                RoLabel {
                    anchors.centerIn: parent
                    text: "Bar " + (index + 1)
                    color: uiState.optionData.keybindingBar === index ? theme.titleText : theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    font.bold: true
                }
            }
        }
        RoLabel {
            x: 12; y: 263
            width: parent.width - 24
            text: "Changes save automatically.\nPress Esc to cancel an assignment."
            color: theme.muted
            font.family: theme.fontFamily
            font.pixelSize: 10
            lineHeight: 1.3
        }
    }

    Repeater {
        model: uiState.optionData.keybindings || []

        delegate: Item {
            required property var modelData
            x: modelData.x - uiState.optionX
            y: modelData.y - uiState.optionY
            width: modelData.width
            height: modelData.height
            visible: !(uiState.optionData.collapsed || false) && uiState.optionData.activeTab === 3

            RoLabel {
                z: 1
                x: 9; y: 6
                text: "SLOT " + (modelData.column + 1)
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 8
                opacity: 0.55
            }

            Rectangle {
                anchors.fill: parent
                radius: 6
                color: modelData.capturing ? theme.rowSelected : theme.fieldFill
                border.width: 1
                border.color: modelData.capturing ? theme.focus : theme.buttonBorder

                RoLabel {
                    x: 9; y: 21
                    width: parent.width - 18
                    text: modelData.capturing ? "Press a key…" : (modelData.value || "")
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    font.bold: true
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
        }
    }

    RoLabel {
        visible: optionRestartButton.visible && panel.tab !== 1
        x: body.x + 12; y: optionRestartButton.y
        height: optionRestartButton.height; verticalAlignment: Text.AlignVCenter
        role: "caption"; text: "Restart to apply graphics changes."
    }
    RoTextButton {
        primary: true
        id: optionRestartButton
        readonly property var restartButtonData: uiState.optionData.restartButton || ({})
        x: (restartButtonData.x || 0) - uiState.optionX
        y: (restartButtonData.y || 0) - uiState.optionY
        width: restartButtonData.width || 0
        height: restartButtonData.height || 0
        visible: !panel.collapsed && !!restartButtonData.visible
        label: optionRestartButton.restartButtonData.label || ""
        labelSize: 10
    }

    RoTextButton {
        primary: true
        id: optionApplyButton
        readonly property var applyButtonData: uiState.optionData.applyButton || ({})
        x: (applyButtonData.x || 0) - uiState.optionX
        y: (applyButtonData.y || 0) - uiState.optionY
        width: applyButtonData.width || 0
        height: applyButtonData.height || 0
        visible: applyButtonData.visible || false
        label: optionApplyButton.applyButtonData.label || ""
        labelSize: 10
    }
}
