import QtQuick

// Reserve space for the controls at the right of a compact title strip.
RoLabel {
    RoTheme { id: theme }
    property int rightInset: 26
    x: theme.contentPadding
    y: 1
    width: Math.max(0, parent.width - x - rightInset)
    height: theme.titleHeight - 2
    role: "title"
    font.pixelSize: theme.titleSize
    fontSizeMode: Text.HorizontalFit
    minimumPixelSize: 10
    elide: Text.ElideRight
}
