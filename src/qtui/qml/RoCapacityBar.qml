import QtQuick

Rectangle {
    id: bar
    required property int used
    required property int capacity
    property int leftInset: 0
    property int rightInset: 0
    property string status: ""
    property alias countName: countLabel.objectName
    RoTheme { id: theme }
    height: 21
    color: theme.rowAlt
    Rectangle { width: parent.width; height: 1; color: theme.divider }
    RoLabel {
        x: bar.leftInset + 10; anchors.verticalCenter: parent.verticalCenter
        width: Math.max(0, bar.width - bar.leftInset - bar.rightInset - 20)
        role: "caption"; text: bar.status || "Slots"; elide: Text.ElideRight
    }
    Rectangle {
        visible: !bar.status
        x: bar.leftInset + 48; width: Math.max(0, bar.width - bar.leftInset - bar.rightInset - 132); height: 5; radius: 2
        anchors.verticalCenter: parent.verticalCenter; color: theme.gaugeTrack
        Rectangle {
            width: parent.width * Math.min(1, bar.used / Math.max(1, bar.capacity))
            height: parent.height; radius: parent.radius
            color: width >= parent.width ? theme.warning : theme.scrollThumb
        }
    }
    RoLabel {
        id: countLabel
        visible: !bar.status
        anchors.right: parent.right; anchors.rightMargin: bar.rightInset + 8
        anchors.verticalCenter: parent.verticalCenter
        text: bar.used + " / " + bar.capacity
        role: "caption"
    }
}
