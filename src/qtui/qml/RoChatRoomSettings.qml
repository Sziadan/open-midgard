import QtQuick

Item {
    id: forms
    property var settings: []
    property var message: ({})
    property var menu: ({})
    RoMenuSurface {
        id: actorMenu
        // Native owns input; this item only paints the same logical rectangles.
        parent: forms.parent.parent
        objectName: "sourceRoomMenu"
        x: (forms.menu.x || 0)*forms.parent.scale; y: (forms.menu.y || 0)*forms.parent.scale
        width: forms.menu.width || 0; height: forms.menu.height || 0
        scale: forms.parent.scale; transformOrigin: Item.TopLeft
        z: 100+(forms.menu.layer || 0); visible: forms.menu.visible || false
        Repeater {
            id: menuRows
            readonly property var entries: forms.menu.rows || []
            model: entries.length
            delegate: RoMenuRow {
                required property int index
                readonly property var modelData: menuRows.entries[index] ?? ({})
                x: forms.menu.padding === undefined ? theme.menuPadding : forms.menu.padding
                y: x + index * height
                width: actorMenu.width - 2*x
                height: forms.menu.rowHeight || theme.menuRowHeight
                hovered: index === forms.menu.hover
                label: modelData.text
            }
        }
    }
    RoTheme { id: theme }
    component SourceButton: RoNativeButton {
        labelSize: height <= 16 ? 10 : 12
    }
    component FieldLabel: RoLabel {
        required property Item field
        x: theme.contentPadding
        y: field.y
        width: Math.max(0, field.x - x - theme.space)
        height: field.height
        role: "caption"
        verticalAlignment: Text.AlignVCenter
    }
    // C++ owns typing and appends at the end. Keep the end and caret in view.
    component RoomField: RoField {
        id: field
        required property var bounds
        required property string value
        property bool selected: false
        x: bounds.x; y: bounds.y; width: bounds.width; height: bounds.height
        Item {
            anchors.fill: parent
            anchors.leftMargin: theme.textInset
            anchors.rightMargin: theme.textInset
            clip: true
            Rectangle {
                anchors.fill: content
                color: theme.focus
                visible: field.editing && field.selected
            }
            RoLabel {
                id: content
                x: Math.min(0, parent.width - width - 2)
                anchors.verticalCenter: parent.verticalCenter
                text: field.value
                color: field.editing && field.selected ? theme.selectionText : theme.ink
            }
            RoCaret {
                objectName: field.objectName + "Caret"
                active: field.editing
                value: content.text
                x: content.x + content.width + 1
                anchors.verticalCenter: parent.verticalCenter
                width: 1; height: 15; color: theme.ink
            }
        }
    }
    component RoomCombo: RoDropDown {
        property var bounds: ({})
        x: bounds.x || 0; y: bounds.y || 0
        width: bounds.width || 0; height: bounds.height || 0
    }
    function buttonById(buttons, id) {
        for (let i = 0; i < buttons.length; ++i)
            if (buttons[i].id === id)
                return buttons[i]
        return ({})
    }
    // The native snapshot includes position. Move existing forms and their
    // painted icons instead of recreating them on every drag event.
    Repeater {
        id: roomForms
        readonly property var entries: forms.settings || []
        model: entries.length
        delegate: Item {
            id: form
            parent: forms.parent
            required property int index
            readonly property var modelData: roomForms.entries[index] || ({})
            objectName: modelData.change?"sourceRoomChange":"sourceRoomMake"
            x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
            z: modelData.layer; visible: modelData.visible
            RoFrame { anchors.fill: parent; titleLabel: roomTitle }
            RoWindowTitle { id: roomTitle; text: form.modelData.caption }
            FieldLabel { field: titleInput; text: "Title" }
            FieldLabel { field: limitCombo; text: "Limit" }
            FieldLabel { field: typeCombo; x: limitCombo.x + limitCombo.width + 8; text: "Type" }
            FieldLabel { field: privacy; text: "Access" }
            FieldLabel { field: passwordInput; text: "Password" }
            RoomField {
                id: titleInput
                objectName: form.objectName+"TitleEdit"
                bounds: form.modelData.titleBounds
                value: form.modelData.title
                editing: !!form.modelData.titleFocused
                selected: !!form.modelData.titleSelected
            }
            RoomField {
                id: passwordInput
                objectName: form.objectName+"PasswordEdit"
                bounds: form.modelData.passwordBounds
                value: form.modelData.masked
                editing: !!form.modelData.passwordFocused
                color: editing || form.modelData.private ? theme.fieldFill : theme.rowAlt
            }
            RoomCombo {
                id: limitCombo
                readonly property var drop: forms.buttonById(form.modelData.buttons || [], 162)
                bounds: form.modelData.peopleCombo || ({})
                label: form.modelData.peopleLabel || ""
                open: !!form.modelData.popupVisible && (form.modelData.popupCount || 0) > 1
                pressed: !!drop.pressed
                hovered: !!drop.hovered
            }
            RoomCombo {
                id: typeCombo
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
                RoLabel {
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
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                RoLabel {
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
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
            Repeater {
                id: roomButtons
                readonly property var entries: form.modelData.buttons || []
                model: entries.length
                delegate: SourceButton {
                    required property int index
                    readonly property var modelData: roomButtons.entries[index] || ({})
                    visible: modelData.id !== 162 && modelData.id !== 163
                    button: modelData
                    labelSize: width < 46 ? 11 : 12
                }
            }
            RoMenuSurface {
                id: popup
                objectName: form.objectName+"Popup"
                z: 4
                visible: form.modelData.popupVisible
                x: form.modelData.popupX
                y: form.modelData.popupY
                width: form.modelData.popupWidth
                height: form.modelData.popupHeight
                clip: true
                readonly property int popupCount: form.modelData.popupCount || 0
                readonly property int popupFirst: form.modelData.popupFirst || 0
                readonly property int popupShown: (form.modelData.popupRows || []).length
                readonly property bool scrollable: popupCount > popupShown
                Repeater {
                    id: popupRows
                    readonly property var entries: form.modelData.popupRows || []
                    model: entries.length
                    delegate: RoMenuRow {
                        required property int index
                        readonly property var modelData: popupRows.entries[index] ?? ""
                        x: 1; y: index * 16
                        width: popup.width - 2 - (popup.scrollable ? 12 : 0)
                        height: 16
                        selected: index === form.modelData.popupSelection
                        label: modelData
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
        anchors.fill: parent
        visible: !!forms.message.loginError && !!forms.message.visible
        z: 9999
        color: "#50122642"
    }
    Rectangle {
        parent: forms.parent.parent
        objectName: "sourceRoomValidation"
        x: (forms.message.x || 0)*forms.parent.scale; y: (forms.message.y || 0)*forms.parent.scale; width: forms.message.width || 0; height: forms.message.height || 0
        scale: forms.parent.scale; transformOrigin: Item.TopLeft
        z: 10000; visible: forms.message.visible || false; color: "transparent"; clip: false
        readonly property bool loginError: !!forms.message.loginError
        RoFrame {
            anchors.fill: parent
            titleLabel: messageTitle
            RoWindowTitle {
                id: messageTitle
                visible: parent.parent.loginError
                text: visible ? "Login error" : ""
            }
        }
        RoField {
            id: messageBody
            x: 10
            y: parent.loginError ? 28 : 22
            width: parent.width - 20
            height: forms.message.bodyHeight || 65
            clip: true
            readonly property int inset: parent.loginError ? 8 : 4
            readonly property real overflow: Math.max(0, messageText.implicitHeight - height + 2 * inset)
            RoLabel {
                id: messageText
                objectName: "sourceRoomValidationText"
                x: messageBody.inset
                y: messageBody.inset - Math.min(messageBody.overflow, forms.message.scrollOffset || 0)
                width: Math.max(0, parent.width - 2 * x)
                text: forms.message.text || ""
                wrapMode: Text.Wrap
                color: theme.ink
                font.pixelSize: 12
                font.family: theme.fontFamily
                textFormat: Text.PlainText
            }
            Rectangle {
                visible: !!forms.message.loginError && messageBody.overflow > 0
                x: parent.width - 5
                width: 3
                radius: 1.5
                height: Math.max(8, parent.height * parent.height / Math.max(1, parent.height + messageBody.overflow))
                y: (parent.height - height) * (messageBody.inset - messageText.y) / Math.max(1, messageBody.overflow)
                color: theme.focus
            }
        }
        SourceButton { objectName: "sourceRoomValidationAccept"; button: forms.message.button || ({}) }
        SourceButton { objectName: "sourceRoomValidationCancel"; visible: forms.message.hasCancel || false; button: forms.message.cancelButton || ({}) }
    }
}
