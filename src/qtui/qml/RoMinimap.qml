import QtQuick 2.15

Item {
    id: hud
    RoTheme { id: theme }
    x: uiState.minimapX
    y: uiState.minimapY
    width: uiState.minimapWidth
    height: uiState.minimapHeight
    visible: uiState.minimapVisible

    // Paint the trim independently of the moving map, labels and markers.
    Canvas {
        anchors.fill: parent
        antialiasing: true
        onPaint: {
            if (!width || !height)
                return
            const c = getContext("2d")
            c.reset()
            c.scale(width / 184, height / 212)
            const navy = "#142441"
            const gold = "#f3d190"
            function enamel(y, h) {
                const g = c.createLinearGradient(0, y, 0, y + h)
                g.addColorStop(0, "#547db1")
                g.addColorStop(0.5, "#294775")
                g.addColorStop(1, navy)
                return g
            }
            function shape(points, fill, outline) {
                c.beginPath()
                c.moveTo(points[0], points[1])
                for (let i = 2; i < points.length; i += 2)
                    c.lineTo(points[i], points[i + 1])
                c.closePath()
                c.fillStyle = fill
                c.fill()
                if (outline) {
                    c.strokeStyle = outline
                    c.stroke()
                }
            }

            c.lineJoin = "round"
            // The entire 164px square stays clear, even at the zoom limits.
            c.fillStyle = navy
            c.fillRect(5, 15, 174, 174)
            c.strokeStyle = gold
            c.strokeRect(6.5, 16.5, 171, 171)
            c.strokeStyle = "#6584af"
            c.strokeRect(7.5, 17.5, 169, 169)
            function plaque(y, halfWidth, h) {
                const l = 92 - halfWidth
                const r = 92 + halfWidth
                const points = [l,y+h/2,l+9,y,r-9,y,r,y+h/2,r-9,y+h,l+9,y+h]
                c.lineWidth = 3
                shape(points, navy, navy)
                c.lineWidth = 1
                shape(points, enamel(y,h), gold)
            }
            plaque(1.5, 60, 17)
            plaque(188.5, 53, 21)
            for (let side = 0; side < 2; ++side) {
                c.save()
                if (side) {
                    c.translate(184, 0)
                    c.scale(-1, 1)
                }
                // Gilded corner guards and a faceted stone halfway down the rim.
                shape([3,14,30,14,20,19,9,19,9,30,3,40], gold, navy)
                shape([3,190,3,164,9,174,9,185,20,185,30,190], gold, navy)
                shape([5,188,5,170,7,175,7,187,19,187,24,188], "#557ca5")
                shape([6,90,11,102,6,114,1,102], gold, navy)
                shape([6,95,9,102,6,109,3,102], "#3385c1", navy)
                shape([6,96,6,103,3.5,102], "#b9ffff")
                // Swept ivory feathers flank the location and coordinates.
                for (let row = 0; row < 2; ++row) {
                    c.save()
                    if (row)
                        c.translate(7, 187)
                    shape([39,8,35,18,26,17,30,14,23,13,18,6,29,9],
                          "#b2d8fa", navy)
                    shape([38,8,36,13,25,11,19,6,31,8], "#fff9e6")
                    c.restore()
                }
                c.restore()
            }
        }
    }

    Rectangle {
        id: minimapMapFrame
        x: (uiState.minimapData.mapX || 0) - parent.x
        y: (uiState.minimapData.mapY || 0) - parent.y
        width: uiState.minimapData.mapWidth || 0
        height: uiState.minimapData.mapHeight || 0
        color: theme.transcript
        clip: true

        Image {
            anchors.fill: parent
            fillMode: Image.Stretch
            smooth: false
            cache: false
            source: parent.visible ? ("image://openmidgard/minimap?rev=" + (uiState.minimapData.imageRevision || 0)) : ""
        }

        Repeater {
            id: minimapDots
            // Moving dots only change position. Keep delegates while the
            // count is stable, preserving the original marker order.
            readonly property var markers: uiState.minimapMarkers
            model: markers.length

            delegate: Rectangle {
                required property int index
                readonly property var modelData: minimapDots.markers[index]
                    || ({ x: 0, y: 0, radius: 0, color: "transparent", compass: false })
                x: modelData.x - (uiState.minimapData.mapX || 0) - modelData.radius
                y: modelData.y - (uiState.minimapData.mapY || 0) - (modelData.compass ? 1 : modelData.radius)
                width: modelData.compass ? 8 : modelData.radius * 2 + 1
                height: modelData.compass ? 2 : modelData.radius * 2 + 1
                radius: modelData.compass ? 0 : width / 2
                color: modelData.color
                border.width: modelData.compass ? 0 : 1
                border.color: theme.ink
                Rectangle {
                    visible: parent.modelData.compass
                    x: 3
                    y: -3
                    width: 2
                    height: 8
                    color: parent.color
                }
            }
        }

        Item {
            readonly property real headingDegrees: ((180 - (((uiState.minimapData.playerDirection || 0) % 8) * 45)) + 360) % 360

            width: 19
            height: 19
            visible: uiState.minimapData.playerVisible || false
            x: (uiState.minimapData.playerX || 0) - (uiState.minimapData.mapX || 0) - width / 2
            y: (uiState.minimapData.playerY || 0) - (uiState.minimapData.mapY || 0) - height / 2
            transformOrigin: Item.Center
            rotation: headingDegrees

            Canvas {
                anchors.fill: parent
                antialiasing: false

                onPaint: {
                    var ctx = getContext("2d")
                    ctx.reset()
                    ctx.fillStyle = "#ffffff"
                    ctx.strokeStyle = "#000000"
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    ctx.moveTo(width / 2, 0.5)
                    ctx.lineTo(width - 1.5, height - 3.5)
                    ctx.lineTo(width / 2, height - 6.5)
                    ctx.lineTo(1.5, height - 3.5)
                    ctx.closePath()
                    ctx.fill()
                    ctx.stroke()
                }
            }
        }
    }

    RoLabel {
        x: 41
        y: 0
        width: Math.max(0, parent.width - 82)
        height: 20
        text: uiState.minimapData.mapName || "Mini Map"
        font.pixelSize: 12
        font.weight: Font.DemiBold
        color: "#fff8de"
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideMiddle
    }
    RoLabel {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 3
        width: 90
        height: 20
        text: uiState.minimapData.coordsText || ""
        font.pixelSize: 11
        font.weight: Font.DemiBold
        color: "#edf8ff"
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 8
    }

    Rectangle {
        x: 3
        y: 1
        width: 18
        height: 18
        radius: 9
        color: "#20355c"
        border.color: "#f3d190"
        Canvas {
            anchors.fill: parent
            antialiasing: true
            onPaint: {
                const c = getContext("2d")
                c.reset()
                c.translate(9, 9)
                for (let i = 0; i < 4; ++i) {
                    c.fillStyle = i === 0 ? "#ff9475" : "#c5e6ff"
                    c.beginPath()
                    c.moveTo(-2, -2)
                    c.lineTo(0, -7)
                    c.lineTo(2, -2)
                    c.lineTo(0, 0)
                    c.fill()
                    c.rotate(Math.PI / 2)
                }
            }
        }
    }
    Rectangle {
        width: uiState.minimapData.closeWidth || 0
        height: uiState.minimapData.closeHeight || 0
        radius: width / 2
        x: (uiState.minimapData.closeX || 0) - parent.x
        y: (uiState.minimapData.closeY || 0) - parent.y
        color: uiState.minimapData.closePressed ? "#5075a6" : "#20355c"
        border.color: "#f3d190"
        RoButtonIcon { symbol: "X"; ink: "#fff8de"; extent: 8 }
    }
}
