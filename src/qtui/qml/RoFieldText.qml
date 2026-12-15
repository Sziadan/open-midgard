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
}
