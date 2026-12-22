import QtQuick

RoFrame {
    id: panel
    objectName: "auctionWindow"
    required property var auction
    readonly property bool selling: !!auction.selling
    readonly property int rowHeight: auction.rowHeight || 20
    RoTheme { id: theme }
    x: auction.x || 0
    y: auction.y || 0
    width: auction.w || 0
    height: auction.h || 0
    visible: width > 0
    z: auction.layer || 0
    titleLabel: title
    RoWindowTitle { id: title; text: "Auction" }

    component Cell: RoLabel {
        height: panel.rowHeight
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        font.pixelSize: theme.numberSize
    }
    component Heading: Cell {
        color: theme.titleTop
        font.weight: Font.DemiBold
    }
    Rectangle {
        x: 8; y: 44
        width: Math.max(0, panel.width - 16); height: 157
        radius: theme.buttonRadius
        color: theme.fieldFill
        border.color: theme.buttonBorder
    }
    Repeater {
        id: auctionControls
        readonly property var entries: panel.auction.controls || []
        model: entries.length
        Item {
            id: control
            required property int index
            readonly property var modelData: auctionControls.entries[index] || ({})
            x: modelData.x; y: modelData.y
            width: modelData.w; height: modelData.h
            HoverHandler { id: hover }
            RoTabButton {
                anchors.fill: parent
                visible: control.modelData.tab
                label: control.modelData.label
                selected: control.modelData.selected
            }
            RoChromeButton {
                anchors.centerIn: parent
                width: 18; height: 14
                visible: control.modelData.close
                label: "×"
                titleControl: true
                hovered: hover.hovered
                pressed: control.modelData.pressed
            }
            RoTextButton {
                anchors.fill: parent
                visible: !control.modelData.tab && !control.modelData.close
                label: control.modelData.label
                primary: control.modelData.primary || control.modelData.selected
                labelSize: theme.numberSize
                hovered: hover.hovered
                pressed: control.modelData.pressed
            }
        }
    }
    Cell { x: 14; y: 52; text: panel.selling ? "Start" : "Query" }
    Cell { x: 176; y: 52; visible: panel.selling; text: "Buy now" }
    Cell { x: 346; y: 52; visible: panel.selling; text: "Hours" }
    Repeater {
        id: auctionFields
        readonly property var entries: panel.auction.fields || []
        model: entries.length
        RoField {
            required property int index
            readonly property var modelData: auctionFields.entries[index] || ({})
            readonly property var draft: modelData
            editing: !!draft.focused
            x: draft.x; y: draft.y
            width: draft.w; height: draft.h
            RoFieldText {
                text: parent.draft.text || ""
                caretIndex: parent.draft.cursor ?? text.length
            }
            RoLabel {
                x: theme.textInset
                anchors.verticalCenter: parent.verticalCenter
                visible: parent.draft.w === 164 && !parent.draft.text && !parent.editing
                text: "Item name or price"
                color: theme.muted
                font.pixelSize: theme.numberSize
            }
        }
    }
    Rectangle {
        x: 9; y: 80
        height: panel.rowHeight
        width: Math.max(0, panel.width - 18)
        color: theme.rowAlt
        Heading { x: 6; text: panel.selling ? "Inventory" : "Item" }
        Heading { visible: !panel.selling; x: 190; text: "Seller" }
        Heading { visible: !panel.selling; x: 299; width: 80; horizontalAlignment: Text.AlignRight; text: "Current" }
        Heading { x: 383; width: 72; horizontalAlignment: Text.AlignRight; text: panel.selling ? "Quantity" : "Buy now" }
    }
    Repeater {
        model: panel.auction.capacity || 0
        Rectangle {
            id: row
            required property int index
            readonly property var item: (panel.auction.rows || [])[index] || ({})
            x: 9; y: (panel.auction.rowTop || 0) + index * panel.rowHeight
            width: panel.width - 18
            height: panel.rowHeight
            color: item.selected ? theme.rowSelected : item.id && rowHover.hovered ? theme.rowHover
                : index % 2 ? theme.button : "transparent"
            HoverHandler { id: rowHover }
            Rectangle { visible: !!row.item.selected; width: 3; height: parent.height; color: theme.focus }
            Image {
                x: 5; y: 1; width: 18; height: 18
                fillMode: Image.PreserveAspectFit
                smooth: uiState.smoothSprites
                source: row.item.id ? "image://openmidgard/item/" + row.item.id
                    + "?identified=" + (row.item.identified ? "1" : "0") : ""
            }
            Cell { x: 27; width: panel.selling ? 350 : 156; text: (row.item.name || "")
                + (!panel.selling && row.item.amount > 1 ? " ×" + row.item.amount : "") }
            Cell { x: 190; width: 103; color: theme.muted; text: row.item.seller || "" }
            Cell { x: 294; width: 85; horizontalAlignment: Text.AlignRight; color: theme.titleTop
                text: row.item.price === undefined ? "" : Number(row.item.price).toLocaleString(Qt.locale(), "f", 0) }
            Cell { x: 382; width: 73; horizontalAlignment: Text.AlignRight
                text: !row.item.id ? "" : panel.selling ? row.item.amount
                    : row.item.buyNow ? Number(row.item.buyNow).toLocaleString(Qt.locale(), "f", 0) : "—" }
        }
    }
    RoLabel {
        x: 12; y: 136; width: panel.width - 24
        horizontalAlignment: Text.AlignHCenter
        visible: !(panel.auction.rows || []).length
        text: panel.auction.waiting ? "Searching…" : panel.selling ? "No eligible items" : "No listings"
        color: theme.muted
    }
    Cell { x: 93; y: 205; visible: !panel.selling; text: "Bid" }
    Rectangle { x: 10; y: 232; height: 1; width: Math.max(0, panel.width-20); color: theme.divider }
    Cell {
        x: 13; y: 239; width: panel.width - 26
        color: theme.muted
        text: panel.auction.status || (panel.selling ? "Select an item to stage it for sale." : "Prices are in Zeny.")
    }
}
