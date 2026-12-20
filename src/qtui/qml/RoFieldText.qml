import QtQuick

// Read-only projection of an editor owned by the native window.
RoLabel {
    RoTheme { id: theme }
    x: theme.textInset
    width: Math.max(0, parent.width - 2 * x)
    height: parent.height
    verticalAlignment: Text.AlignVCenter
    elide: Text.ElideLeft
    clip: true
    property bool showCaret: !!parent && !!parent.editing
    RoCaret {
        active: parent.showCaret
        value: parent.text
        x: Math.max(0, Math.min(parent.width - width, parent.paintedWidth + 1))
        height: Math.min(15, parent.height - 2)
        anchors.verticalCenter: parent.verticalCenter
    }
}
