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
    readonly property var fields: petData.fields || ({})
    RoFrame { anchors.fill: parent; titleLabel: caption }
    RoWindowTitle { id: caption; text: pet.fields.title || "Pet" }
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

    RoPetStats {
        x: 96; y: 24
        width: parent.width - x - 10
        fields: pet.fields
    }

    Item {
        anchors.fill: parent; z: 6; clip: true
        Image {
            objectName: "petPortrait"
            asynchronous: false
            cache: false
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

    RoNameField { z: 7; edit: pet.petData.edit || ({}) }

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
