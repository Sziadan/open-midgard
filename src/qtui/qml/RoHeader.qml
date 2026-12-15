import QtQuick 2.15

Item {
    id: header
    RoTheme { id: theme }
    property real chromeOpacity: 1.0
    property int ornamentMargin: 14
    property Text titleLabel: null
    height: theme.titleHeight
    clip: true
    Rectangle {
        width: parent.width
        height: parent.height + theme.radius
        radius: theme.radius
        opacity: header.chromeOpacity
        antialiasing: true
        // The rounded lower corners are clipped below the title strip.
        gradient: Gradient {
            GradientStop { position: 0; color: theme.sky }
            GradientStop { position: 0.22; color: theme.titleBottom }
            GradientStop { position: 0.42; color: theme.titleBottom }
            GradientStop { position: 0.68; color: theme.titleTop }
        }
    }

    // Draw once at twice logical size so the feather tips stay fine at 200%.
    Canvas {
        // Keep the full caption and the right-hand window controls clear.
        visible: header.width >= 220 && (!header.titleLabel
            || header.titleLabel.x + header.titleLabel.implicitWidth + 10 < x + width / 4)
        width: 104; height: 28
        anchors.right: parent.right; anchors.rightMargin: header.ornamentMargin; y: (header.height - height) / 2
        scale: 0.5
        opacity: header.chromeOpacity * 0.72
        onPaint: {
            var c = getContext("2d")
            c.clearRect(0, 0, width, height)
            c.save()
            c.translate(52, 14)
            c.scale(2, 2)
            for (var side = 0; side < 2; ++side) {
                c.scale(-1, 1)
                c.fillStyle = theme.titleText
                c.globalAlpha = 0.7
                c.beginPath()
                c.moveTo(5, -1)
                c.bezierCurveTo(9, -5, 14, -2, 21, -6)
                c.quadraticCurveTo(18, -1, 10, -1)
                c.lineTo(16, 0)
                c.quadraticCurveTo(13, 2, 9, 1)
                c.lineTo(12, 3)
                c.quadraticCurveTo(8, 4, 5, 1)
                c.fill()
                c.fillRect(22, 0, 1.5, 1.5)
            }
            c.globalAlpha = 1
            c.fillStyle = theme.glint
            c.beginPath()
            c.moveTo(0, -6)
            c.lineTo(4, 0)
            c.lineTo(0, 6)
            c.lineTo(-4, 0)
            c.fill()
            c.restore()
        }
    }
}
