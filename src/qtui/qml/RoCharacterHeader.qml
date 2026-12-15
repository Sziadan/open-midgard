import QtQuick

Item {
    property string title
    property int titleSize: 17
    RoTheme { id: theme }
    x: 1; y: 1; width: parent.width - 2; height: 32; clip: true
    Rectangle {
        width: parent.width; height: parent.height + theme.radius; radius: theme.radius
        gradient: Gradient {
            GradientStop { position: 0; color: "#283e79" }
            GradientStop { position: 0.8; color: "#497bc0" }
        }
    }
    RoWingedCrystal { x: 8; y: 1; scale: 0.28 }
    RoLabel {
        x: 82; height: 30; role: "title"; text: parent.title
        font.family: "Georgia"; font.pixelSize: parent.titleSize; font.letterSpacing: 0.3
        style: Text.Raised; styleColor: theme.titleTop
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: theme.glint }
}
