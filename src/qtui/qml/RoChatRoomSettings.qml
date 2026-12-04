import QtQuick

Item {
    id: forms
    property var settings: []
    property var message: ({})
    property var menu: ({})
    Rectangle {
        // Commerce panes live above uiLayer. Shared source menu18 is a popup
        // above those regular panes, with modal prompts still above it.
        parent: forms.parent.parent
        objectName: "sourceRoomMenu"
        x: (forms.menu.x || 0)*forms.parent.scale; y: (forms.menu.y || 0)*forms.parent.scale
        width: forms.menu.width || 0; height: forms.menu.height || 0
        scale: forms.parent.scale; transformOrigin: Item.TopLeft
        z: 100+(forms.menu.layer || 0); visible: forms.menu.visible || false; color: "#f0f0f0"; clip: true
        Repeater {
            model: forms.menu.rows || []
            delegate: Item {
                required property var modelData; required property int index
                y: index*14; width: parent.width; height: 14
                Rectangle { x: 3; y: 1; width: parent.width-6; height: 12; color: "#32c8c8"; visible: index === forms.menu.hover }
                Text { x: 3; y: 1; width: parent.width-3; height: 14; clip: true; text: modelData.text; textFormat: Text.PlainText; font.family: "Segoe UI"; font.pixelSize: 12; color: "black" }
            }
        }
    }
    RoTheme { id: theme }
    component SourceButton: Rectangle {
        property var button: ({})
        x: button.x || 0; y: button.y || 0; width: button.width || 0; height: button.height || 0
        radius: Math.min(4, height / 2)
        color: button.pressed ? "#d9e3ed" : "#fafaf8"
        border.width: 1
        border.color: button.pressed ? "#537da2" : "#c6cdd2"
        Text {
            anchors.centerIn: parent
            width: parent.width - 2
            text: parent.button.label || ""
            font.pixelSize: parent.height <= 16 ? 10 : 12
            font.family: "Segoe UI"
            color: "#25313c"
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }
    }
    component RoomCombo: Rectangle {
        property var bounds: ({})
        property string label: ""
        property bool open: false
        property bool pressed: false
        property bool hovered: false
        x: bounds.x || 0
        y: bounds.y || 0
        width: bounds.width || 0
        height: bounds.height || 0
        radius: 3
        color: pressed ? theme.buttonPressed : ((hovered || open) ? theme.buttonHover : theme.fieldFill)
        border.width: 1
        border.color: (open || pressed) ? theme.focus : theme.fieldBorder
        Text {
            x: 6
            width: parent.width - 22
            height: parent.height
            text: parent.label
            color: theme.ink
            font.pixelSize: 11
            font.family: theme.fontFamily
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }
        Item {
            anchors.right: parent.right
            anchors.rightMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            width: 8
            height: 5
            rotation: parent.open ? 180 : 0
            Rectangle {
                width: 5
                height: 1.4
                radius: 0.7
                y: 1.5
                rotation: 40
                transformOrigin: Item.Left
                color: theme.muted
                antialiasing: true
            }
            Rectangle {
                x: 3.2
                width: 5
                height: 1.4
                radius: 0.7
                y: 1.5
                rotation: -40
                transformOrigin: Item.Right
                color: theme.muted
                antialiasing: true
            }
        }
    }
    function buttonById(buttons, id) {
        for (let i = 0; i < buttons.length; ++i)
            if (buttons[i].id === id)
                return buttons[i]
        return ({})
    }
    Repeater {
        model: forms.settings
        delegate: Item {
            id: form
            parent: forms.parent
            required property var modelData
            objectName: modelData.change?"sourceRoomChange":"sourceRoomMake"
            x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
            z: modelData.layer; visible: modelData.visible
            RoFrame { anchors.fill: parent }
            Text { x: 22; y: 2; width: parent.width - 40; height: 14; clip: true; text: form.modelData.caption; color: theme.titleText; font.pixelSize: 12; font.family: theme.fontFamily; font.weight: Font.DemiBold; textFormat: Text.PlainText }
            Text { x: 8; y: 24; width: 36; height: 16; clip: true; text: "Title"; color: theme.muted; font.pixelSize: 11; font.family: theme.fontFamily }
            Text { x: 8; y: 49; width: 36; height: 14; clip: true; text: "Limit"; color: theme.muted; font.pixelSize: 11; font.family: theme.fontFamily }
            Text { x: 143; y: 49; width: 38; height: 14; clip: true; text: "Type"; color: theme.muted; font.pixelSize: 11; font.family: theme.fontFamily }
            Rectangle {
                objectName: form.objectName+"TitleEdit"
                x: 45; y: 24; width: 228; height: 16; radius: 3; color: theme.fieldFill; border.width: 1; border.color: theme.fieldBorder; clip: true
                Text { x: 3; text: form.modelData.title; color: theme.ink; font.pixelSize: 12; font.family: theme.fontFamily; textFormat: Text.PlainText }
            }
            Rectangle {
                objectName: form.objectName+"PasswordEdit"
                x: 182; y: 68; width: 90; height: 20; radius: 3
                color: form.modelData.private ? theme.fieldFill : theme.rowAlt
                border.width: 1
                border.color: form.modelData.private ? theme.fieldBorder : theme.divider
                clip: true
                Text {
                    x: 6
                    width: parent.width - 10
                    height: parent.height
                    text: form.modelData.masked
                    color: form.modelData.private ? theme.ink : theme.disabledText
                    font.pixelSize: 12
                    font.family: theme.fontFamily
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
            RoomCombo {
                readonly property var drop: forms.buttonById(form.modelData.buttons || [], 162)
                bounds: form.modelData.peopleCombo || ({})
                label: form.modelData.peopleLabel || ""
                open: !!form.modelData.popupVisible && (form.modelData.popupCount || 0) > 1
                pressed: !!drop.pressed
                hovered: !!drop.hovered
            }
            RoomCombo {
                readonly property var drop: forms.buttonById(form.modelData.buttons || [], 163)
                bounds: form.modelData.classCombo || ({})
                label: form.modelData.classLabel || ""
                open: !!form.modelData.popupVisible && (form.modelData.popupCount || 0) === 1
                pressed: !!drop.pressed
                hovered: !!drop.hovered
            }
            Rectangle {
                id: privacy
                readonly property var bounds: form.modelData.privacy || ({})
                readonly property int split: Math.max(0, (bounds.split || 0) - x)
                x: bounds.x || 0
                y: bounds.y || 0
                width: bounds.width || 0
                height: bounds.height || 0
                radius: 4
                color: theme.fieldFill
                border.width: 1
                border.color: theme.fieldBorder
                Rectangle {
                    x: form.modelData.private ? privacy.split + 1 : 1
                    y: 1
                    width: Math.max(0, (form.modelData.private ? privacy.width - privacy.split : privacy.split) - 2)
                    height: Math.max(0, privacy.height - 2)
                    radius: 3
                    color: theme.rowSelected
                    border.width: 1
                    border.color: theme.focus
                    Behavior on x {
                        NumberAnimation { duration: 120; easing.type: Easing.OutQuad }
                    }
                }
                Text {
                    x: 4
                    width: Math.max(0, privacy.split - 8)
                    height: parent.height
                    text: form.modelData.publicLabel || ""
                    color: form.modelData.private ? theme.muted : theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 12
                    font.weight: form.modelData.private ? Font.Normal : Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                Text {
                    x: privacy.split + 4
                    width: Math.max(0, privacy.width - privacy.split - 8)
                    height: parent.height
                    text: form.modelData.privateLabel || ""
                    color: form.modelData.private ? theme.ink : theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 12
                    font.weight: form.modelData.private ? Font.DemiBold : Font.Normal
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
            Repeater {
                model: form.modelData.buttons
                delegate: SourceButton {
                    required property var modelData
                    visible: modelData.id !== 162 && modelData.id !== 163
                    button: modelData
                }
            }
            Rectangle {
                id: popup
                objectName: form.objectName+"Popup"
                z: 4
                visible: form.modelData.popupVisible
                x: form.modelData.popupX
                y: form.modelData.popupY
                width: form.modelData.popupWidth
                height: form.modelData.popupHeight
                radius: 3
                color: theme.fieldFill
                border.width: 1
                border.color: theme.focus
                clip: true
                readonly property int popupCount: form.modelData.popupCount || 0
                readonly property int popupFirst: form.modelData.popupFirst || 0
                readonly property int popupShown: (form.modelData.popupRows || []).length
                readonly property bool scrollable: popupCount > popupShown
                Repeater {
                    model: form.modelData.popupRows
                    delegate: Item {
                        required property var modelData
                        required property int index
                        y: index * 16
                        width: popup.width - (popup.scrollable ? 12 : 0)
                        height: 16
                        Rectangle {
                            anchors.fill: parent
                            visible: parent.index === form.modelData.popupSelection
                            color: theme.rowSelected
                        }
                        Text {
                            x: 6
                            width: parent.width - 8
                            height: parent.height
                            clip: true
                            text: parent.modelData
                            color: theme.ink
                            font.pixelSize: 12
                            font.family: theme.fontFamily
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                    }
                }
                RoScrollBar {
                    visible: popup.scrollable
                    x: popup.width - 11
                    y: 3
                    width: 8
                    height: Math.max(0, popup.height - 6)
                    thumbX: 0
                    thumbWidth: 6
                    readonly property real span: Math.max(10, height * popup.popupShown / Math.max(1, popup.popupCount))
                    thumbHeight: span
                    thumbY: (height - span) * popup.popupFirst / Math.max(1, popup.popupCount - popup.popupShown)
                }
            }
        }
    }
    Rectangle {
        parent: forms.parent.parent
        objectName: "sourceRoomValidation"
        x: (forms.message.x || 0)*forms.parent.scale; y: (forms.message.y || 0)*forms.parent.scale; width: forms.message.width || 0; height: forms.message.height || 0
        scale: forms.parent.scale; transformOrigin: Item.TopLeft
        z: 10000; visible: forms.message.visible || false; color: "transparent"; clip: false
        RoFrame { anchors.fill: parent }
        Rectangle {
            x: 10; y: 22; width: 260; height: forms.message.bodyHeight || 65; radius: 3; color: theme.fieldFill; border.width: 1; border.color: theme.fieldBorder; clip: true
            Text { objectName: "sourceRoomValidationText"; anchors.fill: parent; anchors.margins: 4; text: forms.message.text || ""; wrapMode: Text.WordWrap; color: theme.ink; font.pixelSize: 12; font.family: theme.fontFamily; textFormat: Text.PlainText }
        }
        SourceButton { button: forms.message.button || ({}) }
        SourceButton { visible: forms.message.hasCancel || false; button: forms.message.cancelButton || ({}) }
    }
}
