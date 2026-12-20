import QtQuick

RoLabel {
    required property int rowIndex
    required property bool scrollVisible
    RoTheme { id: theme }

    // The native chat windows scroll in 14 px steps. Give the font its
    // full line box while keeping the same baseline spacing and hit areas.
    readonly property int pitch: 14
    readonly property int topInset: Math.min(3, Math.floor((parent.height % pitch) / 2))
    x: theme.textInset
    y: rowIndex * pitch + topInset + Math.floor((pitch - height) / 2)
    width: Math.max(0, parent.width - 2 * x - (scrollVisible ? 13 : 0))
    height: Math.max(pitch, Math.ceil(implicitHeight) + 2)
    verticalAlignment: Text.AlignVCenter
    font.pixelSize: 12
    clip: true
}
