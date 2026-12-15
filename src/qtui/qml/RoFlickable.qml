import QtQuick

Flickable {
    id: viewport
    property bool reserveScrollBarSpace: true
    property bool scrollBarOutside: false
    function scrollWheel(delta) {
        cancelFlick()
        contentY = Math.max(0, Math.min(contentHeight - height, contentY - delta * 42 / 120))
    }
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    contentWidth: Math.max(0, width - (reserveScrollBarSpace ? 12 : 0))
    RoScrollBar {
        id: rail
        objectName: viewport.objectName ? viewport.objectName + "ScrollBar" : ""
        parent: viewport.scrollBarOutside ? viewport.parent : viewport
        x: viewport.scrollBarOutside ? viewport.x + viewport.width + 4 : viewport.width - 9
        y: viewport.scrollBarOutside ? viewport.y : 0
        z: viewport.z + 1
        width: 8; height: Math.max(0,viewport.height)
        visible: viewport.visible && viewport.contentHeight > viewport.height && viewport.height > 0
        thumbWidth: width
        thumbHeight: Math.min(height,Math.max(16,height*viewport.height/Math.max(1,viewport.contentHeight)))
        thumbY: (height-thumbHeight)*Math.max(0,Math.min(1,viewport.contentY/Math.max(1,viewport.contentHeight-viewport.height)))
        MouseArea {
            anchors.fill: parent
            preventStealing: true
            property real offset: 0
            function scroll(mouseY) {
                viewport.contentY=Math.max(0,Math.min(viewport.contentHeight-viewport.height,
                    (mouseY-offset)/Math.max(1,rail.height-rail.thumbHeight)*(viewport.contentHeight-viewport.height)))
            }
            onPressed: function(mouse) {
                viewport.cancelFlick()
                offset=mouse.y>=rail.thumbY && mouse.y<=rail.thumbY+rail.thumbHeight ? mouse.y-rail.thumbY : rail.thumbHeight/2
                scroll(mouse.y)
            }
            onPositionChanged: function(mouse) { if(pressed)scroll(mouse.y) }
        }
    }
}
