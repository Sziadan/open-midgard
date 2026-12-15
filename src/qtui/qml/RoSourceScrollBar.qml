import QtQuick

Item {
    id: bar
    property var trackBounds: ({})
    property var thumbBounds: ({})
    property var upBounds: ({})
    property var downBounds: ({})
    property string arrowPrefix: "sourceScrollArrow"
    property bool shown: false
    x: trackBounds.x || 0; y: trackBounds.y || 0
    width: Math.max(0,trackBounds.width || 0); height: Math.max(0,trackBounds.height || 0)
    visible: shown; clip: true
    // Keep the native drag bounds inspectable independently of the inset paint.
    Item {
        objectName: bar.arrowPrefix + "Thumb"
        x: (bar.thumbBounds.x || 0)-bar.x; y: (bar.thumbBounds.y || 0)-bar.y
        width: bar.thumbBounds.width || 0; height: bar.thumbBounds.height || 0
    }
    RoScrollBar {
        anchors.fill: parent
        thumbObjectName: bar.arrowPrefix + "ThumbPaint"
        thumbX: (bar.thumbBounds.x || 0)-bar.x
        thumbY: (bar.thumbBounds.y || 0)-bar.y
        thumbWidth: bar.thumbBounds.width || 0
        thumbHeight: bar.thumbBounds.height || 0
    }
    Repeater {
        model: [bar.upBounds,bar.downBounds]
        delegate: RoScrollArrow {
            required property var modelData
            required property int index
            objectName: bar.arrowPrefix+index
            x: (modelData.x || 0)-bar.x; y: (modelData.y || 0)-bar.y
            width: modelData.width || 0; height: modelData.height || 0
            down: index === 1
        }
    }
}
