import QtQuick

// Allocate a drawing surface only for symbol buttons. The owner keeps its label.
Loader {
    id: glyph
    required property string symbol
    required property color ink
    property real extent: 10
    readonly property string kind: {
        switch (symbol) {
        case "<": case "‹": return "left"
        case ">": case "›": return "right"
        case "^": case "▲": case "▴": return "up"
        case "v": case "▼": case "▾": return "down"
        case "+": return "plus"
        case "-": case "−": case "–": return "minus"
        case "X": case "x": case "×": return "close"
        default: return ""
        }
    }
    active: kind !== ""
    // Keep the half-pixel midpoint of odd-sized native controls at high DPI.
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: 32; height: 32
    scale: Math.max(0, Math.min(extent, parent.width - 2, parent.height - 2)) / 20
    sourceComponent: Canvas {
        readonly property string shape: glyph.kind
        readonly property color ink: glyph.ink
        onShapeChanged: requestPaint()
        onInkChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.clearRect(0, 0, width, height)
            c.save()
            c.translate(width / 2, height / 2)
            c.strokeStyle = ink
            c.lineWidth = 3.5
            c.lineCap = "round"
            c.lineJoin = "round"
            c.beginPath()
            if (shape === "close") {
                c.moveTo(-8, -8); c.lineTo(8, 8)
                c.moveTo(-8, 8); c.lineTo(8, -8)
            } else if (shape === "plus" || shape === "minus") {
                c.moveTo(-8, 0); c.lineTo(8, 0)
                if (shape === "plus") {
                    c.moveTo(0, -8); c.lineTo(0, 8)
                }
            } else {
                if (shape === "left") c.rotate(Math.PI)
                if (shape === "up") c.rotate(-Math.PI / 2)
                if (shape === "down") c.rotate(Math.PI / 2)
                c.moveTo(-4, -8); c.lineTo(4, 0); c.lineTo(-4, 8)
            }
            c.stroke()
            c.restore()
        }
    }
}
