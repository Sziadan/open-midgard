import QtQuick

Canvas {
    property int starCount: 0
    width: 240; height: 100
    scale: 0.5
    transformOrigin: Item.TopLeft
    onPaint: {
        const c = getContext("2d")
        c.save()
        c.scale(2, 2)
        c.clearRect(0, 0, width / 2, height / 2)
        c.translate(width / 4, 25)
        for (let side of [-1, 1]) {
            c.save()
            c.scale(side, 1)
            for (let i = 0; i < 3; ++i) {
                const y = i * 5 - 4
                c.fillStyle = ["#fffaf0", "#d9efff", "#a9d8ff"][i]
                c.beginPath()
                c.moveTo(8, y)
                c.bezierCurveTo(22, y - 9, 36, y + 1, 58 - i * 11, y - 10 + i * 3)
                c.quadraticCurveTo(43 - i * 8, y + 5, 10, y + 4)
                c.fill()
            }
            c.fillStyle = "#ffdf96"
            c.beginPath()
            c.moveTo(0, -17); c.lineTo(12, 0); c.lineTo(0, 17); c.fill()
            c.fillStyle = side < 0 ? "#b3f4ff" : "#51abec"
            c.beginPath()
            c.moveTo(0, -12); c.lineTo(8, 0); c.lineTo(0, 12); c.fill()
            c.fillStyle = side < 0 ? "#478cd7" : "#34509e"
            c.beginPath()
            c.moveTo(0, 3); c.lineTo(8, 0); c.lineTo(0, 12); c.fill()
            for (let j = 0; j < starCount; ++j) {
                const x = 68 + (j * 47 % 105)
                const y = (j * 29 % 40) - 17
                const r = j % 4 === 0 ? 2.4 : 0.8
                c.fillStyle = j % 4 === 0 ? "#ffe5ae" : "#b7dafa"
                c.beginPath()
                c.moveTo(x, y - r * 1.6); c.lineTo(x + r, y)
                c.lineTo(x, y + r * 1.6); c.lineTo(x - r, y); c.fill()
            }
            c.restore()
        }
        c.restore()
    }
}
