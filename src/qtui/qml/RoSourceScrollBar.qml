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
        model: 2
        delegate: RoScrollArrow {
            required property int index
            readonly property var bounds: down ? bar.downBounds : bar.upBounds
            objectName: bar.arrowPrefix+index
            x: (bounds.x || 0)-bar.x; y: (bounds.y || 0)-bar.y
            width: bounds.width || 0; height: bounds.height || 0
            down: index === 1
        }
    }
}
