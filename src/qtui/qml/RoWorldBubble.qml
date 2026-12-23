import QtQuick
import QtQuick.Shapes

Item {
    id: bubble
    required property string kind
    required property string title
    property alias textObjectName: label.objectName
    property bool hovered: false
    readonly property bool shop: kind === "buy" || kind === "sell"
    width: 140; height: 34
    clip: true
    RoTheme { id: theme }
    // Keep the tip on the owner's center line. The tail and body share
    // one outline so there is no seam at fractional UI scales.
    Shape {
        anchors.fill: parent
        antialiasing: true
        ShapePath {
            strokeWidth: 1
            strokeColor: bubble.shop ? theme.gold : theme.buttonBorder
            fillColor: bubble.hovered ? theme.rowHover : theme.fieldFill
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M7 0.5 H133 Q139.5 0.5 139.5 7 V20 Q139.5 26.5 133 26.5 H82 L70 33.5 L72 26.5 H7 Q0.5 26.5 0.5 20 V7 Q0.5 0.5 7 0.5 Z" }
        }
    }
    Loader {
        x: 5; y: 3; width: 22; height: 22
        sourceComponent: bubble.kind === "buy" ? coins : bubble.kind === "sell" ? bag : door
    }
    Component {
        id: door
        // A doorway with a speech bubble for open rooms, a lock for private rooms.
        Shape {
            antialiasing: true
            ShapePath {
                strokeColor: theme.muted; strokeWidth: 1.2
                fillColor: theme.rowAlt; joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M1 4 H12 V19 H1 Z" }
            }
            ShapePath {
                strokeColor: theme.focus; strokeWidth: 1.1
                fillColor: theme.buttonPressed; joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M2 4 L9 6 V21 L2 19 Z" }
            }
            ShapePath {
                strokeColor: theme.ink; strokeWidth: 1.3
                fillColor: theme.fieldFill; joinStyle: ShapePath.RoundJoin
                PathSvg { path: bubble.kind === "locked"
                    ? "M12 6 V4 A3 3 0 0 1 18 4 V6 M10 6 H20 V13 H10 Z"
                    : "M10 1 H18 Q21 1 21 4 V7 Q21 10 18 10 H16 L13 13 V10 H10 Q7 10 7 7 V4 Q7 1 10 1 Z" }
            }
            ShapePath {
                strokeColor: theme.ink; strokeWidth: 1.6; capStyle: ShapePath.RoundCap
                PathSvg { path: bubble.kind === "locked" ? "M15 9 V10.5" : "M11 5.5 h0.1 M14 5.5 h0.1 M17 5.5 h0.1" }
            }
            Rectangle { x: 6; y: 12; width: 2; height: 2; radius: 1; color: theme.focus }
        }
    }
    Component {
        id: bag
        Shape {
            antialiasing: true
            ShapePath {
                strokeColor: "#88512c"; strokeWidth: 1.2; joinStyle: ShapePath.RoundJoin
                fillColor: "#ffcd63"
                PathSvg { path: "M8 6 L5 1 Q8 3 11 1 Q14 3 17 1 L14 6 C24 16 21 21 11 21 C1 21 -2 16 8 6 Z" }
            }
            ShapePath {
                strokeColor: "#ad4933"; strokeWidth: 2; capStyle: ShapePath.RoundCap
                PathSvg { path: "M7 6 H15" }
            }
            ShapePath {
                strokeColor: "#80411f"; strokeWidth: 1.5; fillColor: "transparent"
                PathSvg { path: "M8 10 H14 L8 17 H14 M8 13.5 H14" }
            }
        }
    }
    Component {
        id: coins
        Shape {
            antialiasing: true
            ShapePath {
                strokeColor: "#966023"; strokeWidth: 1.1; fillColor: "#efad35"
                PathSvg { path: "M1 5 H14 V17 C14 21 1 21 1 17 Z M1 9 C1 13 14 13 14 9 M1 13 C1 17 14 17 14 13" }
            }
            ShapePath {
                strokeColor: "#966023"; strokeWidth: 1.1; fillColor: "#ffe990"
                PathSvg { path: "M1 5 A6.5 3 0 1 1 14 5 A6.5 3 0 1 1 1 5 Z M10 13 H21 V18 C21 22 10 22 10 18 Z" }
            }
            ShapePath {
                strokeColor: "#966023"; strokeWidth: 1.1; fillColor: "#ffcf4c"
                PathSvg { path: "M10 13 A5.5 3 0 1 1 21 13 A5.5 3 0 1 1 10 13 Z" }
            }
        }
    }
    RoLabel {
        id: label
        x: 30; width: parent.width - x - 6; height: 27
        text: bubble.title
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        font.pixelSize: 12
    }
}
