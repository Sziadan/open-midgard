import QtQuick 2.15

RoFrame {
    titleLabel: windowCaption
    id: panel
    RoTheme { id: theme }
    readonly property bool inspection: kind === "equipment"
    readonly property bool fullInspection: inspection && width > 256
    readonly property bool mailPanel: kind === "mail" || kind === "mailInbox"
    readonly property bool tallHeader: fullInspection || mailPanel
    showTitle: !inspection && !tallHeader
    showBody: !inspection
    showShadow: !inspection
    property bool nativeInteractive: true
    property var info: ({})
    property string kind: ""
    property string caption: ""
    property string closeAction: "close"
    property alias body: content
    readonly property bool inventoryPanel: kind==="inventory"
    readonly property bool collapsed: inventoryPanel && !!info.mini
    readonly property int titleHeight: tallHeader ? 33 : theme.titleHeight
    visible: !!info.visible
    width: info.width || 400; height: info.height || 420
    x: inventoryPanel ? (info.x || 0) : Math.min(info.x || 0, Math.max(0, parent.width - width))
    y: inventoryPanel ? (info.y || 0) : Math.min(info.y || 0, Math.max(0, parent.height - height))
    focus: visible
    Keys.onEscapePressed: function(event) { uiState.commerceAction(closeAction, {to: kind}); event.accepted = true }
    Loader {
        active: panel.mailPanel
        width: panel.width - 2
        sourceComponent: RoCharacterHeader { title: panel.caption }
    }
    RoWindowTitle { id: windowCaption; visible: panel.showTitle; x: 8; rightInset: panel.inventoryPanel ? 40 : 24; text: panel.caption }
    MouseArea {
        z: panel.inspection ? 2 : 0
        enabled: panel.kind!=="playerMenu"
        x: 0; y: 0; width: parent.width - (panel.inventoryPanel ? 52 : 34); height: panel.titleHeight
        property point start
        property point origin
        onPressed: function(mouse) { start = mapToItem(panel.parent, mouse.x, mouse.y); origin = Qt.point(panel.x, panel.y) }
        onPositionChanged: function(mouse) { if (pressed) { var p = mapToItem(panel.parent, mouse.x, mouse.y); uiState.commerceAction("moveWindow", {to: panel.kind, x: origin.x + p.x - start.x, y: origin.y + p.y - start.y}) } }
        onReleased: {
            if (panel.inventoryPanel) uiState.commerceAction("moveWindow", {to: panel.kind, x: panel.x, y: panel.y, amount: 1})
            else uiState.commerceAction("finishWindowDrag", {to: panel.kind})
        }
    }
    RoChromeButton {
        objectName: panel.inventoryPanel ? "commerceInventoryClose" : "commerceClose_"+panel.kind
        z: panel.inspection ? 2 : 0
        x: parent.width - (panel.tallHeader ? 25 : 18)
        y: panel.tallHeader ? 6 : 2
        width: panel.tallHeader ? 19 : 15
        height: panel.tallHeader ? 20 : 13
        label: "X"; titleControl: true
        MouseArea { anchors.fill: parent; hoverEnabled: true; onEntered: parent.hovered=true; onExited: parent.hovered=false; onClicked: uiState.commerceAction(panel.closeAction, {to: panel.kind}) }
    }
    RoChromeButton {
        objectName: panel.inventoryPanel ? "commerceInventoryMini" : ""
        visible: panel.inventoryPanel
        x: parent.width-35; y: 2; width: 15; height: 13
        label: panel.collapsed ? "B" : "_"; titleControl: true
        MouseArea { anchors.fill: parent; hoverEnabled: true; onEntered: parent.hovered=true; onExited: parent.hovered=false; onClicked: uiState.commerceAction("inventoryMini", {}) }
    }
    Item { id: content; x: panel.inventoryPanel ? 0 : 12; y: panel.inventoryPanel ? theme.titleHeight : panel.titleHeight+8
        width: parent.width - 2*x; height: Math.max(0,parent.height-y-(panel.inventoryPanel ? 0 : 12)); visible: !panel.collapsed }
    MouseArea {
        objectName: panel.inventoryPanel ? "commerceInventoryResize" : ""
        visible: panel.inventoryPanel && !panel.collapsed
        anchors.right: parent.right; anchors.bottom: parent.bottom; width: 15; height: 15
        cursorShape: Qt.SizeFDiagCursor
        RoResizeGrip { anchors.fill: parent }
        property point start
        property size original
        function apply(mouse,finished) {
            var p=mapToItem(panel.parent,mouse.x,mouse.y)
            uiState.commerceAction("resizeInventory",{x:original.width+p.x-start.x,y:original.height+p.y-start.y,amount:finished ? 1 : 0})
        }
        onPressed: function(mouse) { start=mapToItem(panel.parent,mouse.x,mouse.y); original=Qt.size(panel.width,panel.height) }
        onPositionChanged: function(mouse) { if(pressed)apply(mouse,false) }
        onReleased: function(mouse) { apply(mouse,true) }
    }
}
