import QtQuick

Rectangle {
    id: row
    RoTheme { id: theme }
    property string label: ""
    property int labelFormat: Text.PlainText
    property bool selected: false
    property bool hovered: false
    property bool pressed: false
    property bool destructive: false
    implicitHeight: theme.menuRowHeight
    radius: theme.buttonRadius
    color: !enabled ? "transparent" : pressed ? theme.buttonPressed
        : selected ? theme.rowSelected : hovered ? theme.rowHover : "transparent"
    Rectangle {
        visible: row.enabled && (row.selected || row.hovered || row.pressed)
        x: 2; anchors.verticalCenter: parent.verticalCenter
        width: 4; height: 4; rotation: 45; antialiasing: true
        color: row.destructive ? theme.warning : theme.focus
    }
    RoLabel {
        x: 8; width: Math.max(0, parent.width - 16); height: parent.height
        verticalAlignment: Text.AlignVCenter
        text: row.label
        textFormat: row.labelFormat
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10
        elide: Text.ElideRight
        color: !row.enabled ? theme.disabledText : row.destructive ? theme.warning : theme.ink
    }
}
