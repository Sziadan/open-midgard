import QtQuick

// Changing a QVariantList or even a numeric Repeater count resets every
// delegate. Keep slots for the common prefix and update their data in place.
Repeater {
    required property var sourceRows
    readonly property var rows: slots.values
    model: ListModel {
        id: slots
        property var values: []
    }

    function syncRows() {
        const next = sourceRows || []
        // Qt sets index to -1 during removal. Use the fixed rowIndex role
        // for data bindings and retire delegates before dropping their data.
        if (slots.count > next.length)
            slots.remove(next.length, slots.count - next.length)
        slots.values = next
        while (slots.count < next.length)
            slots.append({rowIndex: slots.count})
    }
    onSourceRowsChanged: syncRows()
    Component.onCompleted: syncRows()
}
