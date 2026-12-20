import QtQuick

Item {
    id: taming
    objectName: "sourcePetTaming"
    property var tamingData: ({})
    property real uiScale: 1.0
    x: (tamingData.x || 0) * uiScale
    y: (tamingData.y || 0) * uiScale
    width: tamingData.width || 0
    height: tamingData.height || 0
    scale: uiScale
    transformOrigin: Item.TopLeft
    z: (tamingData.layer || 0)
    visible: tamingData.visible || false
    clip: true
    Image {
        objectName: "petTamingPose"
        anchors.fill: parent
        // Unlike a data URL, the local provider can finish in this same draw.
        asynchronous: false
        source: taming.tamingData.artwork || ""
        smooth: false
        cache: false
    }
}
