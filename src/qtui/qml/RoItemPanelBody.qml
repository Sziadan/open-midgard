import QtQuick

Item {
    id: panel
    required property var contents
    required property int originX
    required property int originY
    required property string countName
    RoTheme { id: theme }
    x: 0
    y: 17
    width: parent.width
    height: parent.height - 17

    Rectangle {
        x: 32; width: Math.max(0, parent.width - x - 1)
        height: Math.max(0, parent.height - 4)
        color: theme.fieldFill
        Rectangle { x: -31; width: 31; height: parent.height; color: theme.rowAlt }
    }

    Repeater {
        id: tabsRepeater
        readonly property var entries: panel.contents.tabs || []
        model: entries.length

        delegate: RoItemTab {
            required property int index
            readonly property var modelData: tabsRepeater.entries[index] || ({})
            x: (modelData.x || 0) - panel.originX
            y: (modelData.y || 0) - panel.originY - panel.y
            width: modelData.width || 0
            height: modelData.height || 0
            selected: !!modelData.active
            label: modelData.label || ""
            visible: !!modelData.visible
        }
    }

    RoScrollBar {
        z: 1
        x: (panel.contents.scrollTrackX || 0) - panel.originX
        y: (panel.contents.scrollTrackY || 0) - panel.originY - panel.y
        width: panel.contents.scrollTrackWidth || 0
        height: panel.contents.scrollTrackHeight || 0
        visible: panel.contents.scrollBarVisible || false
        thumbX: (panel.contents.scrollThumbX || 0) - (panel.contents.scrollTrackX || 0)
        thumbY: (panel.contents.scrollThumbY || 0) - (panel.contents.scrollTrackY || 0)
        thumbWidth: panel.contents.scrollThumbWidth || 0
        thumbHeight: panel.contents.scrollThumbHeight || 0
    }

    readonly property bool stackOption: contents.wholeStack !== undefined
    RoCheckBox {
        objectName: panel.stackOption ? "storageWholeStack" : ""
        visible: panel.stackOption
        z: 2
        x: 8
        anchors.bottom: parent.bottom
        width: 112
        height: 21
        label: "Whole stack"
        checked: !!panel.contents.wholeStack
    }
    RoCapacityBar {
        z: 1
        anchors.bottom: parent.bottom
        width: parent.width
        leftInset: panel.stackOption ? 120 : 0
        countName: panel.countName
        used: panel.contents.currentItemCount || 0
        capacity: panel.contents.maxItemCount || 0
    }
}
