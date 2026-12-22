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
                model: 4
                Rectangle {
                    required property int index
                    x: 10; y: 55 + index * 26; width: parent.width - 20; height: 1
                    color: theme.divider
                }
            }
        }
        Section {
            visible: panel.tab === 0
            y: 185; height: 127; title: "Interface"; glyph: "option"
            RoLabel {
                x: 12; y: 96; role: "caption"
                visible: !!panel.dataModel.applyButton?.visible
                text: "Apply to save sizes."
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
        id: optionTabs
        readonly property var entries: panel.dataModel.tabs || []
        model: entries.length

        delegate: RoTabButton {
            required property int index
            readonly property var control: optionTabs.entries[index] || ({})
            x: control.x - uiState.optionX
            y: control.y - uiState.optionY
            width: control.width
            height: control.height
            visible: !(uiState.optionData.collapsed || false)
            selected: control.active
            join: Math.max(0, uiState.optionData.contentY - control.y - height + 1)
            label: control.label
        }
    }

    Repeater {
        id: optionToggles
        readonly property var entries: panel.dataModel.toggles || []
        model: entries.length
        RoCheckBox {
            required property int index
            readonly property var control: optionToggles.entries[index] || ({})
            x: control.x - panel.x; y: control.y - panel.y
            width: panel.tab === 0 ? body.width - 32 : 60
            height: control.height
            visible: !panel.collapsed
            checked: !!control.checked
            label: control.label
        }
    }
    Repeater {
        id: optionSliders
        readonly property var entries: panel.dataModel.sliders || []
        model: entries.length
        Item {
            required property int index
            readonly property var control: optionSliders.entries[index] || ({})
            x: control.x - panel.x; y: control.y - panel.y
            width: control.width; height: control.height
            visible: !panel.collapsed
            RoLabel {
                visible: panel.tab === 0
                x: -82; width: 80; height: parent.height
                verticalAlignment: Text.AlignVCenter
                text: control.label || ""; color: theme.muted
            }
            RoSlider {
                anchors.fill: parent
                minimum: control.minValue; maximum: control.maxValue
                value: control.value
            }
            RoLabel {
                x: parent.width + 4; width: 44; height: parent.height
                horizontalAlignment: Text.AlignRight; verticalAlignment: Text.AlignVCenter
                text: control.valueText || Math.round(100 * control.value / control.maxValue) + "%"
                color: theme.focus; font.bold: true; font.pixelSize: 11
            }
        }
    }
    Repeater {
        id: graphicsControls
        readonly property var entries: panel.dataModel.graphicsRows || []
        // Preserve row controls across tab changes. A numeric Repeater model
        // rebuilds every delegate even when only one extra row is needed.
        property ListModel slots: ListModel {}
        function ensureRows() {
            while (slots.count < entries.length)
                slots.append({ slotIndex: slots.count })
        }
        onEntriesChanged: ensureRows()
        Component.onCompleted: ensureRows()
        model: slots
        delegate: Rectangle {
            id: row
            required property int index
            readonly property bool inUse: index < graphicsControls.entries.length
            readonly property var setting: graphicsControls.entries[index] || ({
                x: 0, y: 0, width: 0, height: 0, label: "", value: "",
                prevX: 0, prevY: 0, prevWidth: 0, prevHeight: 0,
                nextX: 0, nextY: 0, nextWidth: 0, nextHeight: 0
            })
            readonly property bool dropdown: inUse && setting.prevWidth === 0
            x: setting.x - panel.x; y: setting.y - panel.y
            width: setting.width; height: setting.height
            radius: 4; visible: inUse && !panel.collapsed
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
            Loader {
                active: row.dropdown
                x: row.setting.nextX - row.setting.x; y: row.setting.nextY - row.setting.y
                width: row.setting.nextWidth; height: row.setting.nextHeight
                sourceComponent: RoDropDown {
                    objectName: "groundPromptSkinField"
                    label: row.setting.value; open: !!panel.dataModel.sourceCombo
                }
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
        id: optionKeybindings
        readonly property var entries: panel.dataModel.keybindings || []
        model: entries.length

        delegate: Item {
            required property int index
            readonly property var control: optionKeybindings.entries[index] || ({})
            x: control.x - uiState.optionX
            y: control.y - uiState.optionY
            width: control.width
            height: control.height
            visible: !(uiState.optionData.collapsed || false) && uiState.optionData.activeTab === 3

            RoLabel {
                z: 1
                x: 9; y: 6
                text: "SLOT " + (control.column + 1)
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 8
                opacity: 0.55
            }

            Rectangle {
                anchors.fill: parent
                radius: 6
                color: control.capturing ? theme.rowSelected : theme.fieldFill
                border.width: 1
                border.color: control.capturing ? theme.focus : theme.buttonBorder

                RoLabel {
                    x: 9; y: 21
                    width: parent.width - 18
                    text: control.capturing ? "Press a key…" : (control.value || "")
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
