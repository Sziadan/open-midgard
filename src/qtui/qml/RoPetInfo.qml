import QtQuick

Item {
    id: pet
    property var petData: ({})
    objectName: "sourcePetInfo"
    x: petData.x || 0
    y: petData.y || 0
    width: petData.width || 0
    height: petData.height || 0
    z: petData.layer || 0
    visible: petData.visible || false
    RoTheme { id: theme }
    RoFrame { anchors.fill: parent }
    RoDropDown {
        objectName: "petCommandSelector"
        readonly property var button: (pet.petData.buttons || []).find(b => b.id === 202) || ({})
        x: 160; y: 44; width: 110; height: 18
        visible: !!pet.petData.commandBoxVisible || button.id === 202
        z: 7
        label: "Commands"
        open: !!(pet.petData.menu || {}).visible
        hovered: !!button.hovered || button.state === 1
        pressed: !!button.pressed || button.state === 2
        enabled: button.enabled !== false
    }

    Repeater {
        model: pet.petData.texts || []
        delegate: RoLabel {
            required property var modelData
            required property int index
            readonly property var nextText: (pet.petData.texts || [])[index+1]
            visible: modelData.text !== "< Command >" && !(nextText && nextText.text===modelData.text && nextText.x===modelData.x+1 && nextText.y===modelData.y)
            // Legacy status values left no gutter after longer captions.
            x: {
                if (modelData.x === 145) return 156
                if (modelData.y === 24 && modelData.x === 135) return 135 + theme.textInset
                if (modelData.y === 24 && modelData.x === 100) return 96
                return modelData.x
            }
            y: modelData.y
            width: Math.max(0, pet.width-x-(modelData.y<17?26:8))
            elide: Text.ElideRight
            text: modelData.text || ""
            z: 5
            color: modelData.y < 17 ? theme.titleText : theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 12
            font.weight: modelData.y < 17 ? Font.DemiBold : Font.Normal
            textFormat: Text.PlainText
            renderType: Text.NativeRendering
        }
    }

    Item {
        anchors.fill: parent; z: 6; clip: true
        Image {
            x: 5; y: 21
            width: pet.petData.portrait ? pet.petData.portrait.width : 0
            height: pet.petData.portrait ? pet.petData.portrait.height : 0
            source: pet.petData.portrait ? (pet.petData.portrait.artwork || "") : ""
            smooth: false
        }
    }

    Repeater {
        id: petButtons
        readonly property var entries: pet.petData.buttons || []
        model: entries.length
        delegate: RoNativeButton {
            z: 7
            required property int index
            readonly property var modelData: petButtons.entries[index] || ({})
            button: modelData
            visible: modelData.id !== 202 && x >= 0 && y >= 0 && x < pet.width && y < pet.height
            labelBold: false
            labelSize: modelData.id === 118 && width <= 40 ? 9 : 10
        }
    }

    RoField {
        visible: pet.petData.edit ? pet.petData.edit.visible : false
        z: 7
        x: pet.petData.edit ? pet.petData.edit.x : 0
        y: pet.petData.edit ? pet.petData.edit.y : 0
        width: pet.petData.edit ? pet.petData.edit.width : 0
        height: pet.petData.edit ? pet.petData.edit.height : 0
        editing: !!(pet.petData.edit || {}).focused
        clip: true
        RoFieldText {
            id: editText
            text: pet.petData.edit ? (pet.petData.edit.text || "") : ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 12
            textFormat: Text.PlainText
            renderType: Text.NativeRendering
        }
        Rectangle { x: editText.x + Math.min(editText.width, editText.implicitWidth); y: 2; width: 1; height: parent.height - 4; color: theme.ink; visible: pet.petData.edit ? pet.petData.edit.focused : false }
    }

    RoMenuSurface {
        id: commands
        parent: pet.parent
        objectName: "sourcePetCommandMenu"
        readonly property var menu: pet.petData.menu || ({})
        x: menu.x || 0; y: menu.y || 0; width: menu.width || 0; height: menu.height || 0
        z: menu.layer || 0
        visible: pet.visible && !!menu.visible
        Repeater {
            model: commands.menu.rows || []
            delegate: RoMenuRow {
                required property var modelData
                required property int index
                x: theme.menuPadding; y: theme.menuPadding + index * theme.menuRowHeight
                width: commands.width - 2*x; height: theme.menuRowHeight
                label: modelData; hovered: index === commands.menu.selection
            }
        }
    }
}
