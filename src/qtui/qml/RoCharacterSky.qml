import QtQuick

Item {
    RoTheme { id: theme }
    property bool highlighted: true
    property bool occupied: true
    readonly property real groundY: 2 + (height - 4) * 112 / 133
    Rectangle {
        anchors.fill: parent; anchors.margins: highlighted ? 2 : 1; radius: 7
        gradient: Gradient {
            GradientStop { position: 0; color: highlighted ? "#93c8ff" : "#d4e8ff" }
            GradientStop { position: 0.52; color: highlighted ? "#ffeed7" : "#fff8ef" }
            GradientStop { position: 1; color: theme.rowAlt }
        }
    }
    Canvas {
        // A hidden preview can already have its final size when shown.
        // In that case there is no resize to trigger the initial paint.
        onVisibleChanged: if (visible && available) requestPaint()
        x: 2; y: 2; width: (parent.width - 4) * 2; height: (parent.height - 4) * 2; scale: 0.5; transformOrigin: Item.TopLeft
        opacity: highlighted ? 1 : occupied ? 0.65 : 0.35
        onPaint: {
            const c = getContext("2d")
            c.save()
            c.scale(width / 128, height / 133)
            c.clearRect(0, 0, 128, 133)
            // Cloud banks and distant ridges behind the native sprite.
            c.fillStyle = "#ddffffff"
            for (let side of [-1, 1]) {
                c.save()
                if (side < 0) { c.translate(128, 19); c.scale(-1, 1) }
                c.beginPath()
                c.moveTo(0, 25); c.quadraticCurveTo(9, 21, 14, 30)
                c.quadraticCurveTo(25, 28, 29, 37); c.lineTo(46, 40)
                c.lineTo(0, 40); c.fill()
                c.restore()
            }
            c.fillStyle = "#c3d6ef"
            c.beginPath()
            c.moveTo(0, 74); c.lineTo(13, 66); c.lineTo(33, 82)
            c.lineTo(53, 74); c.lineTo(83, 91); c.lineTo(116, 68)
            c.lineTo(128, 80); c.lineTo(128, 133); c.lineTo(0, 133); c.fill()
            c.fillStyle = "#9bb9e0"
            c.beginPath()
            c.moveTo(0, 83); c.quadraticCurveTo(72, 117, 128, 82)
            c.lineTo(128, 133); c.lineTo(0, 133); c.fill()
            c.fillStyle = "#e7f2ff"
            c.beginPath()
            c.moveTo(0, 106); c.quadraticCurveTo(60, 94, 128, 106)
            c.lineTo(128, 133); c.lineTo(0, 133); c.fill()
            c.translate(64, 112); c.scale(1, 0.23)
            c.fillStyle = "#b5d1ef"; c.strokeStyle = "#ffffff"; c.lineWidth = 3
            c.beginPath(); c.arc(0, 0, 50, 0, 2*Math.PI); c.fill(); c.stroke()
            c.fillStyle = "#f4faff"
            c.beginPath(); c.arc(0, 0, 44, 0, 2*Math.PI); c.fill()
            c.fillStyle = "rgba(55, 85, 140, 0.22)"
            c.beginPath(); c.arc(0, 0, 27, 0, 2*Math.PI); c.fill()
            c.restore()
        }
    }
}
