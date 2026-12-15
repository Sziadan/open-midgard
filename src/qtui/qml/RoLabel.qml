import QtQuick

Text {
    RoTheme { id: theme }
    property string role: "body"
    color: !enabled ? theme.disabledText : role === "title" ? theme.titleText
        : role === "caption" ? theme.muted : theme.ink
    font.family: theme.fontFamily
    font.pixelSize: role === "caption" ? theme.numberSize : theme.fontSize
    font.weight: role === "title" ? Font.DemiBold : Font.Normal
    textFormat: Text.PlainText
    verticalAlignment: role === "title" ? Text.AlignVCenter : Text.AlignTop
    elide: Text.ElideNone
}
