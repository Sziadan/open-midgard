import QtQuick
import QtQuick.Shapes

Item {
    id: glyph
    property string icon: ""
    RoTheme { id: theme }
    property color ink: theme.ink
    property color paper: theme.button
    readonly property var paths: ({
        music: '<path d="M5 11V4l8-2v8M5 6l8-2"/><circle cx="3" cy="12" r="2"/><circle cx="11" cy="10" r="2"/>',
        sound: '<path d="M2 6h3l4-3v10l-4-3H2zM11 6q2 2 0 4M13 4q4 4 0 8"/>',
        close: '<path d="m4 4 8 8M12 4l-8 8"/>',
        minimize: '<path d="M3 9h10"/>',
        expand: '<path d="m3 5 5 5 5-5"/>',
        compact: '<rect x="2" y="2" width="4" height="4" rx=".5"/><rect x="10" y="2" width="4" height="4" rx=".5"/><rect x="2" y="10" width="4" height="4" rx=".5"/><rect x="10" y="10" width="4" height="4" rx=".5"/>',
        details: '<path d="M6 3h8M6 8h8M6 13h8M2 3h1M2 8h1M2 13h1"/>',
        status: '<rect x="1" y="2" width="14" height="12" rx="1.5"/><circle cx="5" cy="6" r="1.5"/><path d="M3 12v-1a2 2 0 0 1 4 0v1M10 5h3M10 8h3M10 11h2"/>',
        filter: '<path d="M1 3H15L9.5 9V13L6.5 15V9Z"/>',
        option: '<path d="m6.5 1-.4 1.8-1.5.9-1.8-.6-1.5 2.6 1.4 1.2v1.9l-1.4 1.3 1.5 2.6 1.8-.6 1.5.9.4 1.8h3l.4-1.8 1.5-.9 1.8.6 1.5-2.6-1.4-1.3V6.9l1.4-1.2-1.5-2.6-1.8.6-1.5-.9L9.5 1z"/><circle cx="8" cy="8" r="2.3"/>',
        items: '<path d="M5 3V1.5h6V3M3 14V6c0-4 10-4 10 0v8zM3 6l5 2 5-2"/><rect x="5" y="10" width="6" height="3" rx=".5"/>',
        equip: '<path d="m5 1.5 1.5 1.5h3L11 1.5 15 5l-2.5 3-1-1v7.5h-7V7l-1 1L1 5zM6 5l2 1 2-1M6 12h4"/>',
        skill: '<path d="m8 4-3-1-4 .3v10L5 13l3 1 3-1 4 .3v-10L11 3zM8 4v10M3 6l2.5.5M3 9l2.5.5M11.5 5.5v5M9.5 8h4"/>',
        map: '<path d="m1 3.5 4.5-2 4.5 2 5-2v11l-5 2-4.5-2-4.5 2zM5.5 2v10"/><path d="M7.5 7a2.5 2.5 0 0 1 5 0c0 1.5-2.5 4-2.5 4S7.5 8.5 7.5 7z" fill="PAPER"/><circle cx="10" cy="7" r=".6"/>',
        comm: '<path d="M5 5V1.5h10V9h-3M1 5h10v7H6l-4 3v-3H1zM3.5 8.5h.1M6 8.5h.1M8.5 8.5h.1"/>',
        friend: '<circle cx="5" cy="5" r="2"/><circle cx="11.5" cy="6" r="1.5"/><path d="M1 14v-2c0-4 8-4 8 0v2M11 10c3-.5 4 1.5 4 4M10 1h4v2"/>',
        mail: '<rect x="1.5" y="3" width="13" height="10" rx="1.5"/><path d="M2 4l6 5 6-5"/>',
        quest: '<path d="M5 1.5h6v2.2H5z"/><path d="M4 3.2h8V14.5H4z"/><path d="M6.2 7.2 7.5 8.5 10 6M6 11h4"/>'
    })

    function attr(source, name) {
        const match = new RegExp(name + '="([^"]*)"').exec(source)
        return match ? match[1] : ""
    }

    function roundedRect(x, y, w, h, rx) {
        rx = Math.max(0, Math.min(rx, w / 2, h / 2))
        if (rx <= 0)
            return "M" + x + " " + y + "h" + w + "v" + h + "h" + (-w) + "z"
        return "M" + (x + rx) + " " + y
            + "h" + (w - 2 * rx)
            + "a" + rx + " " + rx + " 0 0 1 " + rx + " " + rx
            + "v" + (h - 2 * rx)
            + "a" + rx + " " + rx + " 0 0 1 " + (-rx) + " " + rx
            + "h" + (-(w - 2 * rx))
            + "a" + rx + " " + rx + " 0 0 1 " + (-rx) + " " + (-rx)
            + "v" + (-(h - 2 * rx))
            + "a" + rx + " " + rx + " 0 0 1 " + rx + " " + (-rx) + "z"
    }

    function circlePath(cx, cy, r) {
        return "M" + (cx - r) + " " + cy
            + "a" + r + " " + r + " 0 1 0 " + (2 * r) + " 0"
            + "a" + r + " " + r + " 0 1 0 " + (-2 * r) + " 0"
    }

    function iconShapes() {
        const body = glyph.paths[glyph.icon]
        if (!body)
            return []
        const result = []
        const markup = String(body)
        const tags = /<(path|rect|circle)\b([^>]*)\/?>/g
        let match
        while ((match = tags.exec(markup)) !== null) {
            const tag = match[1]
            const source = match[2]
            if (tag === "path")
                result.push({ d: glyph.attr(source, "d"), fill: glyph.attr(source, "fill") === "PAPER" })
            else if (tag === "rect")
                result.push({ d: glyph.roundedRect(Number(glyph.attr(source, "x")), Number(glyph.attr(source, "y")), Number(glyph.attr(source, "width")), Number(glyph.attr(source, "height")), Number(glyph.attr(source, "rx") || 0)), fill: false })
            else if (tag === "circle")
                result.push({ d: glyph.circlePath(Number(glyph.attr(source, "cx")), Number(glyph.attr(source, "cy")), Number(glyph.attr(source, "r"))), fill: false })
        }
        return result
    }

    readonly property var shapes: iconShapes()

    function strokeAt(index) {
        return glyph.shapes.length > index ? glyph.shapes[index] : null
    }

    Item {
        width: 18
        height: 18
        x: glyph.width / 18
        y: glyph.height / 18
        scale: Math.min(glyph.width, glyph.height) / 18
        transformOrigin: Item.TopLeft

        Shape {
            anchors.fill: parent
            antialiasing: true

            ShapePath {
                strokeColor: glyph.ink
                strokeWidth: glyph.strokeAt(0) ? 1.25 : 0
                fillColor: glyph.strokeAt(0) && glyph.strokeAt(0).fill ? glyph.paper : "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: glyph.strokeAt(0) ? glyph.strokeAt(0).d : "M0 0" }
            }
            ShapePath {
                strokeColor: glyph.ink
                strokeWidth: glyph.strokeAt(1) ? 1.25 : 0
                fillColor: glyph.strokeAt(1) && glyph.strokeAt(1).fill ? glyph.paper : "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: glyph.strokeAt(1) ? glyph.strokeAt(1).d : "M0 0" }
            }
            ShapePath {
                strokeColor: glyph.ink
                strokeWidth: glyph.strokeAt(2) ? 1.25 : 0
                fillColor: glyph.strokeAt(2) && glyph.strokeAt(2).fill ? glyph.paper : "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: glyph.strokeAt(2) ? glyph.strokeAt(2).d : "M0 0" }
            }
            ShapePath {
                strokeColor: glyph.ink
                strokeWidth: glyph.strokeAt(3) ? 1.25 : 0
                fillColor: glyph.strokeAt(3) && glyph.strokeAt(3).fill ? glyph.paper : "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: glyph.strokeAt(3) ? glyph.strokeAt(3).d : "M0 0" }
            }
            ShapePath {
                strokeColor: glyph.ink
                strokeWidth: glyph.strokeAt(4) ? 1.25 : 0
                fillColor: glyph.strokeAt(4) && glyph.strokeAt(4).fill ? glyph.paper : "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: glyph.strokeAt(4) ? glyph.strokeAt(4).d : "M0 0" }
            }
            ShapePath {
                strokeColor: glyph.ink
                strokeWidth: glyph.strokeAt(5) ? 1.25 : 0
                fillColor: glyph.strokeAt(5) && glyph.strokeAt(5).fill ? glyph.paper : "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: glyph.strokeAt(5) ? glyph.strokeAt(5).d : "M0 0" }
            }
        }
    }
}
