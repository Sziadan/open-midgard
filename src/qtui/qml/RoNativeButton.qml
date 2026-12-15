import QtQuick

// Passive presentation for controls whose input remains owned by C++.
RoChromeButton {
    property var button: ({})
    x: button.x || 0; y: button.y || 0
    width: button.width || 0; height: button.height || 0
    enabled: button.enabled !== false
    label: button.label || ""
    labelSize: 11
    pressed: !!button.pressed || button.state === 2
    hovered: !!button.hovered || button.state === 1
    titleControl: y < 17 && (label === "x" || label === "X" || label === "×" || label === "_")
}
