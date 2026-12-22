import QtQuick 2.15

Item {
    id: hub
    objectName: "commerceOverlay"
    anchors.fill: parent
    z: pending!==null || !!view.promptKind || !!(view.playerMenu&&view.playerMenu.visible) ? 3000 : 30
    RoTheme { id: theme }
    property real uiScale: 1
    property Item windowLayer: scaledUi
    property var windowLayers: ({})
    property var view: uiState.commerceData || ({})
    property var dragItem: ({})
    property bool shiftAtDrop: false
    property string dragFrom: ""
    property bool dragging: false
    readonly property var pending: view.quantityTransfer || null
    property var hoverTile: null
    component CommercePane: RoCommercePanel {
        required property int baseLayer
        parent: hub.windowLayer
        z: hub.windowLayers[kind] ?? baseLayer
    }
    Rectangle {
        id: itemTooltip
        // Lift the tooltip alone; raising every panel obscures item details.
        parent: hub.parent
        objectName: "commerceItemTooltip"
        visible: hub.hoverTile !== null && !hub.dragging
        scale: hub.uiScale
        transformOrigin: Item.TopLeft
        property point anchor: hub.hoverTile ? hub.hoverTile.mapToItem(hub,hub.hoverTile.width/2,0) : Qt.point(0,0)
        width: Math.max(0,Math.min(360,(hub.width-4)/hub.uiScale,Math.ceil(hoverName.implicitWidth)+16))
        height: Math.ceil(hoverName.implicitHeight)+12
        x: Math.max(2,Math.min(hub.width-width*scale-2,anchor.x-width*scale/2))
        y: Math.max(2,anchor.y-height*scale+2)
        color: theme.tooltipBackground; border.color: theme.tooltipBorder; radius: theme.buttonRadius; z: 5000
        RoLabel {
            id: hoverName
            objectName: "commerceItemTooltipText"
            x: 8; y: 6; width: parent.width-16
            text: hub.hoverTile ? (hub.hoverTile.item.hoverText || hub.hoverTile.item.name || "") : ""
            color: hub.hoverTile ? (hub.hoverTile.item.nameColor || theme.titleText) : theme.titleText
            font.family: theme.fontFamily; font.pixelSize: 14; wrapMode: Text.Wrap
        }
    }
    function send(action, args) { uiState.commerceAction(action, args || {}) }
    RoRowRepeater {
        id: shopSigns
        sourceRows: hub.view.shopBoards || []
        Rectangle {
            parent: scaledUi
            required property int rowIndex
            readonly property var modelData: shopSigns.rows[rowIndex] ?? ({})
            property bool nativeInteractive:true
            objectName:"commerceShopBoard_"+modelData.target
            x:Math.max(0,Math.min(scaledUi.width-width,modelData.x-width/2)); y:modelData.y-height-12
            width:Math.min(240,Math.max(100,shopLabel.implicitWidth+30)); height:32; radius:7
            color:boardMouse.containsMouse?theme.rowHover:theme.bodyTop; border.color:theme.gold; border.width:1
            RoLabel { id:shopLabel; anchors.centerIn:parent; width:Math.min(210,implicitWidth); text:modelData.title; color:theme.ink; font.pixelSize:12; font.bold:true; elide:Text.ElideRight }
            MouseArea {
                id: boardMouse
                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                property var pressedTarget
                onPressed: pressedTarget = modelData.target
                onClicked: if (pressedTarget === modelData.target) hub.send("browseShop", {target: pressedTarget})
            }
        }
    }
    function icon(item) { return "image://openmidgard/item/" + item.id + "?identified=" + (item.identified ? "1" : "0") }
    function transferAction(to) {
        if (to === "trade") return "offerTrade"
        if (to === "mail") return "stageMailItem"
        return "transfer"
    }
    function transfer(from, to, item) {
        const moveAll = (from === "cart" || to === "cart") && (view.wholeStack || shiftAtDrop)
        if (item.count > 1 && !moveAll) {
            quantity.text = "1"
            send("quantityStart", {from:from, to:to, index:item.index, id:item.id})
        }
        else send(transferAction(to), {from:from, to:to, index:item.index, id:item.id, amount:moveAll ? item.count : 1})
    }
    function drop(to) {
        if (dragFrom === "cart" && to === "vending") send("offerVend", {index:dragItem.index})
        else if (dragFrom === "vending" && to !== "vending") send("removeVend", {index:dragItem.index})
        else if (dragFrom === "inventory" && to === "mail") {
            if (!view.mailPending && !view.mailAttachmentPending && !view.mailAttachment)
                transfer(dragFrom, to, dragItem)
        }
        else if ((dragFrom === "inventory" && (to === "cart" || to === "trade")) || (dragFrom === "cart" && to === "inventory")) transfer(dragFrom,to,dragItem)
    }
    function dropAt(x,y) {
        var logical=scaledUi.mapFromItem(hub,x,y)
        if (uiState.skillSelectVisible && uiState.skillSelectData.productionConfirmation
            && logical.x >= uiState.skillSelectX && logical.x < uiState.skillSelectX + uiState.skillSelectWidth
            && logical.y >= uiState.skillSelectY && logical.y < uiState.skillSelectY + uiState.skillSelectHeight) return false
        // The scene is rendered offscreen, so resolve internal drops directly
        // against its panels rather than relying on a native drag service.
        var target=null
        function consider(panel) {
            if (panel.kind && panel.visible && panel.body) {
                var p = panel.mapFromItem(hub, x, y)
                if (panel.contains(p) && (!target || panel.z >= target.z)) target = panel
            }
        }
        for (var j = 0; j < windowLayer.children.length; ++j) consider(windowLayer.children[j])
        if(target){var local=target.body.mapFromItem(hub,x,y);if(target.body.contains(local) && (target.kind!=="trade" || local.x<target.body.width/2))drop(target.kind);return true}
        if (dragFrom === "cart" && uiState.storageVisible && uiState.storageHeight > 34
            && logical.x >= uiState.storageX && logical.x < uiState.storageX + uiState.storageWidth
            && logical.y >= uiState.storageY + 17 && logical.y < uiState.storageY + uiState.storageHeight) {
            transfer("cart", "storage", dragItem)
            return true
        }
        if(dragFrom==="vending"){send("removeVend",{index:dragItem.index});return true}
        return false
    }
    component Button: RoTextButton {
        signal clicked()
        width: 100; height: 28; labelSize: 11
        MouseArea { anchors.fill: parent; enabled: parent.enabled; hoverEnabled: true
            onEntered: parent.hovered = true
            onExited: { parent.hovered = false; parent.pressed = false }
            onPressed: parent.pressed = true
            onReleased: parent.pressed = false
            onClicked: parent.clicked()
        }
    }
    component Field: RoField {
        id: field
        signal editingFinished()
        property alias text: editor.text
        property alias input: editor
        editing: editor.activeFocus
        width: 120; height: 28
        TextInput { selectionColor: theme.focus; selectedTextColor: theme.selectionText; id: editor; anchors.fill: parent; anchors.leftMargin: theme.textInset; anchors.rightMargin: theme.textInset; verticalAlignment: TextInput.AlignVCenter; color: theme.ink; font.family: theme.fontFamily; font.pixelSize: 12; selectByMouse: true; clip: true; onEditingFinished:field.editingFinished() }
    }
    component Tile: Rectangle {
        id: tile
        objectName: "commerceTile_" + sourceKind + "_" + item.index
        required property var item
        property string sourceKind: "inventory"
        Component.onDestruction: if (hub && hub.hoverTile === tile) hub.hoverTile = null
        width: sourceKind==="inventory" || sourceKind==="cart" ? 35 : 46; height: width; radius: 5
        color: "transparent"
        Rectangle {
            anchors.fill: parent; anchors.margins: 1; radius: 4
            color: mouse.containsMouse ? theme.rowHover : theme.button
            border.color: tile.item.equipped ? theme.gold : mouse.containsMouse ? theme.focus : theme.buttonBorder
        }
        Image { anchors.centerIn: parent; width: 30; height: 30; source: tile.item.id ? hub.icon(tile.item) : ""; smooth: uiState.smoothSprites }
        Rectangle { anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 1; visible:tile.item.count>1; width:Math.min(tile.width-2,stackLabel.implicitWidth+6); height:14; radius:3; color:theme.stackBackground
            RoLabel { id:stackLabel; objectName:"commerceStackLabel_"+tile.sourceKind+"_"+tile.item.index; anchors.centerIn:parent; width:parent.width-2; horizontalAlignment:Text.AlignHCenter; fontSizeMode:Text.HorizontalFit; minimumPixelSize:9; text:tile.item.count; color:theme.titleText; font.bold:true; font.pixelSize:11 }
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton | Qt.RightButton
            preventStealing: true
            property point origin
            onEntered: hub.hoverTile = tile
            onExited: if (hub.hoverTile === tile) hub.hoverTile = null
            onPressed: function(event) { origin = Qt.point(event.x,event.y); hub.dragItem = tile.item; hub.dragFrom = tile.sourceKind }
            onPositionChanged: function(event) {
                if (pressedButtons & Qt.LeftButton) {
                    if (Math.abs(event.x-origin.x)+Math.abs(event.y-origin.y)>6) hub.dragging = true
                    var p=mapToItem(hub,event.x,event.y);var logical=scaledUi.mapFromItem(hub,p.x,p.y);ghost.x=logical.x-20;ghost.y=logical.y-20
                }
            }
            onReleased: function(event) {
                if (hub.dragging) {
                    var p=mapToItem(hub,event.x,event.y)
                    hub.shiftAtDrop = !!(event.modifiers & Qt.ShiftModifier)
                    if (!hub.dropAt(p.x,p.y) && hub.dragFrom==="inventory")
                        hub.send("externalDrop",{index:hub.dragItem.index,id:hub.dragItem.id,x:p.x,y:p.y})
                    hub.shiftAtDrop = false
                    hub.dragging=false
                }
                else if (event.button===Qt.RightButton) { var p=mapToItem(hub,event.x,event.y);hub.send("describe",{from:tile.sourceKind,index:tile.item.index,id:tile.item.id,x:p.x+12,y:p.y+12}) }
            }
            onCanceled: hub.dragging=false
            onDoubleClicked: if(tile.sourceKind==="inventory")hub.send("use",{index:tile.item.index})
        }
    }
    component Status: RoLabel { text: hub.view.status || ""; color: theme.muted; font.pixelSize: 10; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight }

    component DetailIcon: Item {
        id: detailIcon
        property bool overlayOnly: false
        property int gearIndex: -1
        required property var item
        required property string sourceKind
        property int offerRow: -1
        objectName: "commerceDetail_" + sourceKind + "_" + (offerRow >= 0 ? offerRow : item.index)
        width: 32; height: 32
        Component.onDestruction: if (hub && hub.hoverTile === detailIcon) hub.hoverTile = null
        Image { anchors.fill: parent; source: detailIcon.overlayOnly ? "" : hub.icon(detailIcon.item); smooth: uiState.smoothSprites }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            hoverEnabled: true
            onEntered: hub.hoverTile = detailIcon
            onExited: if (hub.hoverTile === detailIcon) hub.hoverTile = null
            onClicked: function(event) {
                var p = mapToItem(hub,event.x,event.y)
                hub.hoverTile = null
                hub.send("describe",{from:detailIcon.sourceKind,index:detailIcon.item.index,
                    id:detailIcon.item.id,row:detailIcon.offerRow,x:p.x+12,y:p.y+12})
            }
        }
    }

    Item {
        id: scaledUi
        // Native pointer targets are direct children, including dynamic shop boards.
        objectName: "commerceInputLayer"
        z: 1
        width: hub.uiScale > 0 ? hub.width / hub.uiScale : hub.width
        height: hub.uiScale > 0 ? hub.height / hub.uiScale : hub.height
        scale: hub.uiScale > 0 ? hub.uiScale : 1
        transformOrigin: Item.TopLeft
    }
    Repeater {
        model: ["inventory","cart"]
        Item {
            id: bagHost
            required property string modelData
        CommercePane {
            id: bag
            property string modelData: bagHost.modelData
            objectName: "commerce_" + modelData
            kind: modelData; info: hub.view[modelData] || ({})
            caption: modelData==="inventory" ? "Inventory" : "Cart inventory"
            baseLayer: modelData==="inventory" ? 1 : 2
            function scrollWheel(delta) {
                if (!collapsed && bagScroll.visible) bagScroll.scrollWheel(delta)
            }
            Item { parent: bag.body; anchors.fill: parent
                Rectangle {
                    visible: bag.kind === "inventory"
                    x: 32; width: Math.max(0, parent.width - x - 1); height: parent.height
                    color: theme.fieldFill
                    Rectangle { x: -31; width: 31; height: parent.height; color: theme.rowAlt }
                }
                Column { id: tabs; spacing: 0; width: 32; height: bag.kind==="inventory" ? 81 : 0
                    Repeater { model: bag.kind==="inventory" ? ["Usable","Equipment","Other"] : []
                        RoItemTab {
                            required property int index
                            objectName: "commerceInventoryTab_" + index
                            interactive: true; selected: hub.view.inventoryTab === index
                            label: ["Use", "Eqp", "Etc"][index]
                            onClicked: hub.send("inventoryTab", {tab:index})
                        }
                    }
                }
                RoCheckBox {
                    visible: bag.kind === "cart"
                    objectName: visible ? "cartWholeStack" : ""
                    x: 4; y: 4; width: 112; height: 24
                    checked: !!hub.view.wholeStack
                    label: "Whole stack"
                    hovered: stackMouse.containsMouse
                    pressed: stackMouse.pressed
                    MouseArea {
                        id: stackMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: hub.send("toggleWholeStack", {})
                    }
                }
                RoFlickable {
                    id: bagScroll
                    objectName: "commerceScroll_" + bag.kind
                    reserveScrollBarSpace: bag.kind!=="inventory"; scrollBarOutside: bag.kind==="inventory"; anchors.top: parent.top; anchors.topMargin: bag.kind==="inventory" ? 0 : 36; anchors.left: parent.left; anchors.leftMargin: bag.kind==="inventory" ? 36 : 0; anchors.right: parent.right; anchors.rightMargin: bag.kind==="inventory" ? 20 : 0; anchors.bottom: footer.top; anchors.bottomMargin: bag.kind==="inventory" ? 0 : 6; clip: true; contentHeight: Math.max(height,grid.height)
                    Grid { id: grid; width: parent.width; columns: Math.max(1,Math.floor(bag.kind==="inventory" ? width/32 : (width+4)/39)); spacing: bag.kind==="inventory" ? 0 : 4
                        readonly property var items: bag.kind === "inventory" ? uiState.inventoryRows : uiState.cartRows
                        readonly property int cellSize: bag.kind === "inventory" ? 32 : 35
                        readonly property int capacity: columns * (bag.kind === "inventory"
                            ? Math.floor(bagScroll.height / 32) : Math.ceil(bagScroll.height / 39))
                        // Empty cells need only their background. Keep actual tiles stable
                        // when resizing the bag changes the number of placeholders.
                        Repeater {
                            model: grid.items.length
                            Tile {
                                required property int index
                                width: grid.cellSize; height: width
                                item: grid.items[index] || ({index:0,id:0,count:0})
                                sourceKind: bag.kind
                            }
                        }
                        Repeater {
                            model: Math.max(0, grid.capacity - grid.items.length)
                            Item {
                                width: grid.cellSize; height: width
                                Rectangle {
                                    anchors.fill: parent; anchors.margins: 1; radius: 4
                                    color: theme.rowAlt; border.color: theme.divider
                                }
                            }
                        }
                    }
                    DropArea { anchors.fill: parent; keys:["commerce-item"]; onDropped: function(drop) { hub.drop(bag.kind);drop.acceptProposedAction() } }
                }
                Column {
                    id: footer
                    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                    spacing: 3
                    RoCapacityBar {
                        visible: bag.kind === "inventory"
                        width: parent.width; height: 19
                        used: hub.view.inventoryCount || 0; capacity: 100
                        status: hub.view.status || ""
                        countName: visible ? "commerceFooter_inventory" : ""
                        rightInset: hub.view.hasCart ? 96 : 12
                    }
                    RoLabel {
                        visible: bag.kind === "cart"
                        objectName: visible ? "commerceFooter_cart" : ""
                        text: (hub.view.cartCount||0)+" / "+(hub.view.cartCapacity||100)+" slots · Weight "+(hub.view.cartWeight||0)+" / "+(hub.view.cartMaxWeight||0)
                        color: theme.muted; font.pixelSize: 10
                    }
                    Status { width: parent.width; visible: bag.kind!=="inventory"; height: visible ? 28 : 0 }
                }
                Button { objectName:"commerceCartButton"; visible: bag.kind==="inventory" && !!hub.view.hasCart; label: "Cart"; x: parent.width-88; y: parent.height-20; width: 68; height: 18; onClicked: hub.send("cart") }
            }
        }
        }
    }

    CommercePane {
        id: vend; objectName: "commerce_vending"; kind: "vending"; info: hub.view.vending || ({}); caption: hub.view.vendingActive ? "Vending · Open" : "Create vending shop"; baseLayer:3
        Item { parent: vend.body; anchors.fill: parent
            Column { id: vendHeader; width: parent.width; spacing: 6
                RoLabel { text: hub.view.vendingActive ? "Your shop is open. Close it to edit stock." : "Drag cart items below. Drag a listing out to remove it."; width: parent.width; wrapMode: Text.WordWrap; color: theme.muted; font.pixelSize: 11 }
                Field { id: shopTitle; width: parent.width; text: "My shop"; input.maximumLength: 79; enabled: !hub.view.vendingActive && !hub.view.vendingPending }
                Rectangle {
                    width: parent.width; height: 22; radius: theme.buttonRadius; color: theme.rowAlt
                    RoLabel { x: 8; anchors.verticalCenter: parent.verticalCenter; role: "caption"; text: "Item" }
                    RoLabel { x: 56; anchors.verticalCenter: parent.verticalCenter; role: "caption"; text: "Quantity" }
                    RoLabel { x: 124; anchors.verticalCenter: parent.verticalCenter; role: "caption"; text: "Zeny each" }
                }
            }
            RoFlickable { anchors.top: vendHeader.bottom; anchors.topMargin: 8; anchors.bottom: vendFooter.top; anchors.bottomMargin: 8; width: parent.width; clip: true; contentHeight: Math.max(height,vendRows.height)
                Column { id: vendRows; width: parent.width; spacing: 5
                    Repeater { model: hub.view.draft || []
                        Rectangle { required property var modelData; width: vendRows.width; height: vendAmount.y + vendAmount.height + 5; color: theme.rowAlt; radius: 4
                            Tile { x:4; y:5; item: modelData; sourceKind:"vending" }
                            RoLabel {
                                id: listingName
                                objectName: "commerceListingName_" + modelData.index
                                x: 56; y: 7; width: parent.width - x - 6
                                text: modelData.name; font.pixelSize: 11
                                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                            }
                            Field { id: vendAmount; objectName:"commerceListingAmount_"+modelData.index; x:56; y:listingName.y+listingName.height+4; width:62; height:25; text: modelData.count; input.validator: IntValidator { bottom:1; top:32767 } enabled: !hub.view.vendingActive && !hub.view.vendingPending
                                onEditingFinished: if(input.acceptableInput && vendPrice.input.acceptableInput)hub.send("editVend",{index:modelData.index,amount:Number(text),price:Number(vendPrice.text)})
                            }
                            Field { id: vendPrice; x:124; y:vendAmount.y; width:110; height:25; text:modelData.price; input.validator: IntValidator { bottom:1; top:1000000000 } enabled: !hub.view.vendingActive && !hub.view.vendingPending
                                onEditingFinished: if(input.acceptableInput && vendAmount.input.acceptableInput)hub.send("editVend",{index:modelData.index,amount:Number(vendAmount.text),price:Number(text)})
                            }
                            Button { x:parent.width-66; y:vendAmount.y; width:60; height:24; label:"Remove"; enabled: !hub.view.vendingActive && !hub.view.vendingPending; onClicked:hub.send("removeVend",{index:modelData.index}) }
                        }
                    }
                }
                DropArea { anchors.fill: parent; keys:["commerce-item"]; onDropped: function(drop){hub.drop("vending");drop.acceptProposedAction()} }
            }
            Column { id:vendFooter; width:parent.width; anchors.bottom:parent.bottom; spacing:6
                RoLabel { objectName:"commerceVendingSlots"; text:(hub.view.draft||[]).length+" / "+(hub.view.vendingSlots||0)+" listings"; color:theme.muted; font.pixelSize:11 }
                Button { label:hub.view.vendingActive ? "Close shop" : hub.view.vendingPending ? "Opening…" : "Open shop"; enabled:!hub.view.vendingPending; primary:true
                    onClicked: if(hub.view.vendingActive)hub.send("close",{to:"vending"});else{vend.forceActiveFocus();Qt.callLater(function(){hub.send("openVend",{text:shopTitle.text})})}
                }
                Status { width:parent.width; height:28 }
            }
        }
    }

    CommercePane {
        id:trade; objectName:"commerce_trade"; kind:"trade"; info:hub.view.trade||({}); caption:"Trade · "+(hub.view.partner||"Player"); baseLayer:4
        Item { parent:trade.body; anchors.fill:parent
            RoLabel { id:tradeHeading; width:parent.width; text:hub.view.tradeIncoming ? "Trade invitation from "+hub.view.partner : hub.view.tradeWaiting ? "Waiting for the other player…" : "Review both offers. Lock your offer, then confirm the exchange."; color:theme.ink; font.pixelSize:12; wrapMode:Text.WordWrap }
            Row { visible:!!hub.view.tradeIncoming; anchors.top:tradeHeading.bottom; anchors.topMargin:16; spacing:8
                Button { label:"Accept"; primary:true; onClicked:hub.send("tradeReply",{amount:1}) }
                Button { label:"Decline"; onClicked:hub.send("tradeReply",{amount:0}) }
            }
            Row { id:tradeSides; visible:!!hub.view.tradeActive; anchors.top:tradeHeading.bottom; anchors.topMargin:10; width:parent.width; height:Math.max(0,tradeFooter.y-y-8); spacing:12
                Repeater { model:["local","remote"]
                    Rectangle { id:side; required property string modelData; width:(tradeSides.width-12)/2; height:tradeSides.height; color:theme.rowAlt; radius:6
                        property bool mine:modelData==="local"
                        RoLabel {
                            id: offerHeading
                            objectName: "commerceTradeHeading_" + side.modelData
                            x: 10; y: 8; width: parent.width - 20
                            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                            text: side.mine ? "Your offer" + (hub.view.localLocked ? " · Locked" : "")
                                : (hub.view.partner || "Player") + (hub.view.tradePartnerLevel !== undefined ? " Lv" + hub.view.tradePartnerLevel : "")
                                  + (hub.view.tradePartnerCode ? " (" + hub.view.tradePartnerCode + ")" : "")
                                  + (hub.view.remoteLocked ? " · Locked" : "")
                            color: theme.ink; font.bold: true; font.pixelSize: 12
                        }
                        RoFlickable { x:8; y:Math.max(32,offerHeading.y+offerHeading.height+4); width:parent.width-16; height:Math.max(0,parent.height-y-34); contentHeight:Math.max(height,offerRows.height); clip:true
                            Column { id:offerRows; width:parent.width; spacing:5
                                RoRowRepeater {
                                    id: offerItems
                                    sourceRows: (side.mine ? hub.view.localOffer : hub.view.remoteOffer) || []
                                    Row {
                                        required property int rowIndex
                                        readonly property var modelData: offerItems.rows[rowIndex]
                                        width: offerRows.width; spacing: 6
                                        DetailIcon { item:modelData; sourceKind:side.mine ? "trade-local" : "trade-remote"; offerRow:side.mine ? -1 : rowIndex }
                                        RoLabel { objectName: "commerceTradeItem_" + side.modelData + "_" + rowIndex; width:parent.width-38; anchors.verticalCenter:parent.verticalCenter; text:modelData.count+" × "+modelData.name; wrapMode:Text.Wrap; color:theme.ink; font.pixelSize:11 }
                                    }
                                }
                            }
                            DropArea { anchors.fill:parent; keys:["commerce-item"]; enabled:side.mine&&!hub.view.tradeCancelRequired&&!hub.view.localLocked&&!hub.view.lockPending&&!hub.view.addPending; onDropped:function(drop){hub.drop("trade");drop.acceptProposedAction()} }
                        }
                        RoLabel { objectName: "commerceTradeZeny_" + side.modelData; x:10; anchors.bottom:parent.bottom; anchors.bottomMargin:10; text:(side.mine?hub.view.localZeny||0:hub.view.remoteZeny||0)+" Zeny"; color:theme.ink; font.pixelSize:12 }
                    }
                }
            }
            Column { id: tradeFooter; anchors.bottom:parent.bottom; width:parent.width; spacing:6
                Flow {
                    width: parent.width; spacing: 6; visible: !!hub.view.tradeActive
                    // Keep the offer and its actions on one line in compact trade windows.
                    readonly property real actionWidth: Math.max(78, Math.min(94, (width - 100 - 60 - 4*spacing - 18)/3))
                    Field { id:tradeZeny; width:100; text:"0"; input.validator:IntValidator { bottom:0; top:2147483647 } enabled:!hub.view.tradeCancelRequired&&!hub.view.localLocked&&!hub.view.lockPending }
                    Button { label:"Offer Zeny"; width:parent.actionWidth; enabled:!hub.view.tradeCancelRequired&&!hub.view.localLocked&&!hub.view.lockPending&&!hub.view.addPending; onClicked:hub.send("tradeZeny",{amount:Number(tradeZeny.text)}) }
                    Button { objectName:"commerceLockTrade"; label:hub.view.localLocked?"Locked":"Lock offer"; width:parent.actionWidth; enabled:!hub.view.tradeCancelRequired&&!hub.view.localLocked&&!hub.view.lockPending&&!hub.view.addPending; onClicked:hub.send("lockTrade") }
                    Button { objectName:"commerceCommitTrade"; label:hub.view.commitPending?"Confirming…":"Confirm trade"; width:parent.actionWidth+18; primary:true; enabled:!hub.view.tradeCancelRequired&&!!hub.view.localLocked&&!!hub.view.remoteLocked&&!hub.view.commitPending; onClicked:hub.send("commitTrade") }
                    Button { objectName:"commerceCancelTrade"; label:"Cancel"; width:60; onClicked:hub.send("close",{to:"trade"}) }
                }
                Status { width:parent.width; height:30 }
            }
        }
    }

    CommercePane {
        id:shop; objectName:"commerce_shop"; kind:"shop"; info:hub.view.shop||({}); caption:"Player shop"; baseLayer:5
        RoFlickable { parent:shop.body; anchors.fill:parent; contentHeight:shopRows.height; clip:true
            Column { id:shopRows; width:parent.width; spacing:8
                Repeater { model:hub.view.shopItems||[]
                    Rectangle { required property var modelData; width:shopRows.width; height:70; color:theme.rowAlt; radius:5
                        DetailIcon { x:6; y:8; item:modelData; sourceKind:"shop" }
                        RoLabel { x:45; y:7; width:parent.width-50; text:modelData.name; elide:Text.ElideRight; color:theme.ink; font.pixelSize:12 }
                        RoLabel { x:45; y:26; width:parent.width-50; fontSizeMode:Text.HorizontalFit; minimumPixelSize:9; elide:Text.ElideRight; text:modelData.price+" Zeny each · "+modelData.count+" available"; color:theme.muted; font.pixelSize:10 }
                        Field { id:buyAmount; x:45; y:41; width:70; height:25; text:"1"; input.validator:IntValidator { bottom:1; top:32767 } }
                        Button { objectName:"commerceBuy_"+modelData.index; x:125; y:41; height:25; label:"Buy"; onClicked:hub.send("buy",{index:modelData.index,amount:Number(buyAmount.text),shopQuoteId:modelData.shopQuoteId}) }
                    }
                }
                Status { width:parent.width; height:35 }
            }
        }
    }
    CommercePane {
        id: inbox
        objectName: "commerce_mailInbox"
        kind: "mailInbox"
        info: hub.view.mailInbox || ({})
        caption: "Mail inbox"
        baseLayer: 5
        property string removalAction: ""
        property int removalId: 0
        readonly property int selectedMailId: hub.view.mailSelected || 0
        readonly property bool canRemove: !!hub.view.mailDetail && !!hub.view.mailSelected
            && !hub.view.mailReadPending && !hub.view.mailClaimPending && !hub.view.mailRemovalPending
            && !mail.visible && !hub.view.mailPending
        onVisibleChanged: if (!visible) removalAction = ""
        onSelectedMailIdChanged: removalAction = ""
        Column {
            parent: inbox.body
            anchors.fill: parent
            spacing: 6
            Item {
                width: parent.width; height: 28
                RoLabel {
                    readonly property int count: (hub.view.mailMessages || []).length
                    text: count === 1 ? "1 letter" : count + " letters"
                    color: theme.titleTop; font.weight: Font.DemiBold
                    anchors.verticalCenter: parent.verticalCenter
                }
                Button {
                    objectName: "mailInboxRefresh"
                    anchors.right: parent.right
                    label: hub.view.mailNew ? "Refresh · New mail" : "Refresh inbox"
                    width: hub.view.mailNew ? 140 : 100
                    enabled: !hub.view.mailReadPending && !mail.visible && !hub.view.mailPending
                    onClicked: hub.send("refreshMail")
                }
            }
            RoField {
                width: parent.width; height: 112
                RoLabel {
                    anchors.centerIn: parent; color: theme.muted
                    visible: !(hub.view.mailMessages || []).length
                    text: "Your inbox is empty."
                }
                RoFlickable {
                    objectName: "commerceMailMessages"
                    anchors.fill: parent; anchors.margins: 4
                    contentHeight: messageRows.height
                    Column {
                        id: messageRows
                        width: parent.width
                        RoRowRepeater {
                            id: mailRows
                            sourceRows: hub.view.mailMessages || []
                            delegate: Rectangle {
                                id: letterRow
                                required property int rowIndex
                                required property int index
                                readonly property var modelData: mailRows.rows[rowIndex] ?? ({})
                                readonly property bool selected: modelData.id === hub.view.mailSelected
                                width: messageRows.width; height: 26; radius: theme.buttonRadius
                                color: selected ? theme.focus : readMouse.containsMouse ? theme.rowHover
                                    : index % 2 ? theme.button : theme.fieldFill
                                enabled: !hub.view.mailReadPending && modelData.id !== hub.view.mailRemovalId
                                    && !mail.visible && !hub.view.mailPending
                                opacity: enabled ? 1 : 0.65
                                Rectangle {
                                    x: 7; y: 10; width: 6; height: 6; radius: 3
                                    visible: !letterRow.modelData.read
                                    color: letterRow.selected ? theme.glint : theme.gold
                                }
                                RoLabel {
                                    x: 19; width: 112; anchors.verticalCenter: parent.verticalCenter
                                    text: letterRow.modelData.sender || "—"
                                    font.weight: Font.DemiBold; elide: Text.ElideRight
                                    color: letterRow.selected ? theme.titleText : theme.titleTop
                                }
                                RoLabel {
                                    x: 138; width: parent.width - x - 6; anchors.verticalCenter: parent.verticalCenter
                                    text: letterRow.modelData.title; elide: Text.ElideRight
                                    color: letterRow.selected ? theme.titleText : theme.ink
                                }
                                MouseArea {
                                    id: readMouse
                                    anchors.fill: parent; hoverEnabled: true
                                    property var pressedLetter
                                    onPressed: pressedLetter = letterRow.modelData.id
                                    onClicked: if (pressedLetter === letterRow.modelData.id) hub.send("readMail", {id: pressedLetter})
                                }
                            }
                        }
                    }
                }
            }
            RoField {
                width: parent.width; height: Math.max(0, parent.height - 224)
                RoLabel {
                    anchors.centerIn: parent; color: theme.muted
                    visible: !hub.view.mailDetail
                    text: hub.view.mailReadPending ? "Opening letter…" : "Select a letter to read it"
                }
                RoFlickable {
                    anchors.fill: parent; anchors.margins: 9
                    contentHeight: details.height
                    Column {
                        id: details
                        width: parent.width
                        spacing: 5
                        property var message: hub.view.mailDetail
                        RoLabel {
                            width: parent.width
                            text: details.message ? details.message.title + "\n" + details.message.sender : ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            font.bold: true
                            color: theme.ink
                        }
                        RoLabel {
                            width: parent.width
                            text: details.message ? details.message.body : ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: theme.ink
                        }
                        RoLabel {
                            width: parent.width
                            visible: text.length > 0
                            text: {
                                const m = details.message
                                if (!m) return ""
                                const item = m.item ? m.amount + " × " + m.item : ""
                                return m.zeny ? (item ? item + "\n" : "") + m.zeny + " Zeny" : item
                            }
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: theme.muted
                        }
                    }
                }
            }
            Row {
                spacing: 6
                Button {
                    objectName: "mailInboxClaim"
                    width: 136
                    label: hub.view.mailClaimPending ? "Check attachments" : "Claim attachments"
                    enabled: !hub.view.mailReadPending && !hub.view.mailRemovalPending
                        && !mail.visible && !hub.view.mailPending
                        && (hub.view.mailClaimPending ? hub.view.mailClaimCanCheck
                            : !!hub.view.mailDetail && (!!hub.view.mailDetail.zeny
                                || (!!hub.view.mailDetail.item && !!hub.view.mailDetail.amount)))
                    onClicked: {
                        if (hub.view.mailClaimPending)
                            hub.send("checkMailClaim")
                        else
                            hub.send("claimMail", {id: hub.view.mailSelected})
                    }
                }
                readonly property bool confirming: inbox.removalAction !== ""
                    && inbox.removalId === hub.view.mailSelected && inbox.canRemove
                Button {
                    objectName: "mailInboxDelete"
                    width: 110
                    label: parent.confirming
                        ? (inbox.removalAction === "deleteMail" ? "Confirm delete" : "Confirm return")
                        : "Delete"
                    enabled: parent.confirming || (inbox.canRemove && !hub.view.mailDetail.amount
                        && !hub.view.mailDetail.zeny)
                    onClicked: {
                        if (parent.confirming) {
                            hub.send(inbox.removalAction, {id: inbox.removalId})
                            inbox.removalAction = ""
                        } else {
                            inbox.removalId = hub.view.mailSelected
                            inbox.removalAction = "deleteMail"
                        }
                    }
                }
                Button {
                    objectName: "mailInboxReturn"
                    width: 118
                    label: parent.confirming ? "Cancel" : "Return to sender"
                    enabled: parent.confirming || (inbox.canRemove && !!hub.view.mailDetail.sender)
                    onClicked: {
                        if (parent.confirming) {
                            inbox.removalAction = ""
                        } else {
                            inbox.removalId = hub.view.mailSelected
                            inbox.removalAction = "returnMail"
                        }
                    }
                }
            }
            Status {
                width: parent.width
                height: 32
                text: hub.view.mailRemovalTimedOut ? "Message status unconfirmed. Refresh the inbox or reconnect."
                    : hub.view.mailRemovalPending ? "Waiting for the server to update the message…"
                    : hub.view.mailReadPending ? "Waiting for the message…"
                    : hub.view.mailClaimCanCheck ? "Attachment status unconfirmed. Check your inventory and Zeny."
                    : hub.view.mailClaimPending ? "Waiting for mail attachments…" : (hub.view.status || "")
            }
        }
    }
    CommercePane {
        id:mail; objectName:"commerce_mail"; kind:"mail"; info:hub.view.mail||({}); caption:"Write mail"; baseLayer:6
        readonly property var friends: hub.view.mailFriends || []
        readonly property int recipientRevision: hub.view.mailRecipientRevision || 0
        property bool picking: false
        function applyRecipient() {
            picking = false
            recipient.text = hub.view.mailTo || ""
        }
        onRecipientRevisionChanged: applyRecipient()
        onVisibleChanged: {
            picking = false
            if (visible) applyRecipient()
        }
        Keys.onEscapePressed: function(event) {
            if (picking) picking = false
            else hub.send("close", {to: "mail"})
            event.accepted = true
        }
        Item {
            id: mailForm
            objectName: "commerceMailForm"
            parent: mail.body
            anchors.fill: parent
            enabled: !hub.view.mailPending
            RoLabel {
                text: "Recipient"; height: 30; verticalAlignment: Text.AlignVCenter
                color: theme.titleTop; font.weight: Font.DemiBold
            }
            Field {
                id: recipient
                x: 70; width: parent.width - x - 94; height: 30
                input.objectName: "mailRecipient"
                input.maximumLength: 23
            }
            Button {
                objectName: "mailPickFriend"
                width: 88; height: 30; x: parent.width - width
                label: mail.picking ? "Back" : "Friends"
                onClicked: mail.picking = !mail.picking
            }
            Item {
                visible: !mail.picking
                anchors.fill: parent
                RoLabel {
                    y: 38; text: "Subject"; height: 30; verticalAlignment: Text.AlignVCenter
                    color: theme.titleTop; font.weight: Font.DemiBold
                }
                Field {
                    id: mailSubject
                    x: 70; y: 38; width: parent.width - x; height: 30
                    input.objectName: "mailSubject"
                    input.maximumLength: 39
                }
                RoLabel { y: 80; text: "Message"; color: theme.titleTop; font.weight: Font.DemiBold }
                RoLabel {
                    readonly property int bytes: encodeURIComponent(mailBody.text).replace(/%[a-fA-F0-9]{2}/g, "x").length
                    id: mailLength
                    anchors.right: parent.right; y: 81
                    text: bytes + " / 199 bytes"; role: "caption"
                    color: bytes > 199 ? theme.warning : theme.muted
                }
                RoField {
                    y: 101; width: parent.width; height: parent.height - y - 93
                    editing: mailBody.activeFocus
                    RoFlickable {
                        id: letter
                        anchors.fill: parent; anchors.margins: 8
                        contentHeight: mailBody.height
                        reserveScrollBarSpace: false
                        TextEdit {
                            id: mailBody; objectName: "mailBody"
                            width: letter.width - 11; height: Math.max(letter.height, contentHeight)
                            color: theme.ink; font.family: theme.fontFamily; font.pixelSize: 13
                            selectionColor: theme.focus; selectedTextColor: theme.selectionText
                            wrapMode: TextEdit.Wrap; selectByMouse: true; textFormat: TextEdit.PlainText
                            onCursorRectangleChanged: {
                                if (cursorRectangle.y < letter.contentY) letter.contentY = cursorRectangle.y
                                else if (cursorRectangle.y + cursorRectangle.height > letter.contentY + letter.height)
                                    letter.contentY = cursorRectangle.y + cursorRectangle.height - letter.height
                            }
                        }
                    }
                }
                Rectangle {
                    width: parent.width; height: 42; y: parent.height - 85
                    radius: theme.buttonRadius; border.color: theme.divider; color: theme.rowAlt
                    RoLabel {
                        objectName: "mailComposerAttachment"
                        x: 10; width: parent.width - (removeMailItem.visible ? 115 : 20)
                        anchors.verticalCenter: parent.verticalCenter
                        text: hub.view.mailAttachmentTimedOut ? "Attachment status unconfirmed. You can close this draft."
                            : hub.view.mailAttachmentPending ? "Waiting for attachment…"
                            : hub.view.mailAttachmentNeedsReset ? "Remove attachment before resending"
                            : hub.view.mailAttachment || "Drag an item here from your inventory"
                        color: hub.view.mailAttachment ? theme.titleTop : theme.muted
                        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    }
                    Button {
                        id: removeMailItem; objectName: "mailComposerRemoveItem"
                        x: parent.width - width - 7; y: 7; width: 92
                        label: "Remove item"; visible: !!hub.view.mailAttachment
                        enabled: !hub.view.mailAttachmentPending
                        onClicked: hub.send("clearMailItem")
                    }
                }
                Status {
                    anchors.bottom: parent.bottom; width: parent.width - 126; height: 34
                    verticalAlignment: Text.AlignVCenter
                }
                Button {
                    objectName: "mailSend"
                    anchors.bottom: parent.bottom; anchors.right: parent.right
                    width: 118; height: 34
                    label: hub.view.mailPending ? "Sending…" : "Send mail"
                    primary: true
                    enabled: !hub.view.mailAttachmentPending && !hub.view.mailAttachmentNeedsReset && mailLength.bytes <= 199
                    onClicked: hub.send("mail", {text: recipient.text, subject: mailSubject.text, body: mailBody.text})
                }
            }
            Rectangle {
                objectName: "mailFriendPicker"
                visible: mail.picking
                y: 38; height: parent.height - y; width: parent.width
                color: theme.fieldFill; radius: theme.buttonRadius; border.color: theme.fieldBorder
                RoLabel { x: 12; y: 10; text: "Choose a friend"; color: theme.titleTop; font.weight: Font.DemiBold }
                RoLabel { anchors.centerIn: parent; visible: !mail.friends.length; text: "Your friend list is empty."; color: theme.muted }
                RoFlickable {
                    anchors.fill: parent; anchors.margins: 5; anchors.topMargin: 34
                    contentHeight: friendRows.height
                    Column {
                        id: friendRows; width: parent.width
                        Repeater {
                            model: mail.friends
                            Rectangle {
                                required property var modelData
                                required property int index
                                objectName: "mailFriend_" + index
                                width: parent.width; height: 32; radius: theme.buttonRadius
                                color: pick.containsMouse ? theme.rowHover : index % 2 ? theme.button : theme.fieldFill
                                Rectangle {
                                    x: 9; y: 13; width: 6; height: 6; radius: 3
                                    color: modelData.online ? theme.online : theme.disabledText
                                }
                                RoLabel { x: 24; width: parent.width - 90; anchors.verticalCenter: parent.verticalCenter; text: modelData.name; elide: Text.ElideRight }
                                RoLabel { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; role: "caption"; text: modelData.online ? "Online" : "Offline" }
                                MouseArea {
                                    id: pick; anchors.fill: parent; hoverEnabled: true
                                    onClicked: {
                                        recipient.text = modelData.name
                                        mail.picking = false
                                        mailSubject.input.forceActiveFocus()
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    CommercePane {
        id:equipment; objectName:"commerce_equipment"; kind:"equipment"; info:hub.view.equipment||({}); caption:"Equipment · "+(hub.view.equipmentOwner||"Player"); baseLayer:7
        RoEquipment {
            id: inspectedGear
            objectName: "inspectedEquipment"
            anchors.fill: parent
            heading: equipment.caption
            info: equipment.visible ? (hub.view.inspection || {}) : ({})
            previewSource: info.source || ""
            inspectedHover: hub.hoverTile && hub.hoverTile.sourceKind === "equipment" ? hub.hoverTile.gearIndex : -1
            Repeater {
                id: inspectionSlots
                readonly property var entries: inspectedGear.gear || []
                model: entries.length
                delegate: Loader {
                    required property int index
                    readonly property var modelData: inspectionSlots.entries[index] ?? ({})
                    id: hitBox
                    active: modelData.occupied
                    x: modelData.cardX; y: modelData.cardY
                    width: modelData.cardWidth; height: modelData.cardHeight
                    sourceComponent: DetailIcon {
                        overlayOnly: true
                        gearIndex: hitBox.index
                        item: hitBox.modelData.item
                        sourceKind: "equipment"
                    }
                }
            }
        }
    }
    MouseArea {
        objectName: "commerceContextDismiss"
        parent: scaledUi
        anchors.fill: parent
        z: 99
        visible: context.visible
        property bool nativeInteractive: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: function(mouse) {
            var point=context.mapFromItem(this,mouse.x,mouse.y)
            if(!context.contains(point)) hub.send("contextClose")
        }
    }
    RoMenuSurface {
        id: context
        parent: scaledUi
        objectName: "commerce_playerMenu"
        property bool nativeInteractive: true
        property var info: hub.view.playerMenu || ({})
        property int selected: -1
        readonly property var actions: info.actions || []
        readonly property var target: info.target || 0
        onTargetChanged: {
            selected = -1
            if (contextList) contextList.contentY = 0
            if (visible) forceActiveFocus()
        }
        visible: !!info.visible
        z: 100
        width: Math.min(info.width || 264, Math.max(0, parent.width - 8))
        height: Math.min(theme.menuRowHeight + 2*theme.menuPadding + actions.length*theme.menuRowHeight,
                         Math.max(0, parent.height - 8))
        x: Math.max(0, Math.min(info.x || 0, parent.width - width))
        y: Math.max(0, Math.min(info.y || 0, parent.height - height))
        focus: visible
        onVisibleChanged: {
            selected = -1
            contextList.contentY = 0
            if (visible) forceActiveFocus()
        }
        onSelectedChanged: {
            if (selected < 0) return
            var top = selected * theme.menuRowHeight
            contextList.contentY = Math.max(0, Math.min(top, Math.max(contextList.contentY, top + theme.menuRowHeight - contextList.height)))
        }
        function advance(direction) {
            if (!actions.length) return
            var next = selected
            for (var i = 0; i < actions.length; ++i) {
                next = next < 0 ? (direction > 0 ? 0 : actions.length - 1)
                    : (next + direction + actions.length) % actions.length
                if (actions[next].enabled) { selected = next; return }
            }
        }
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Down) advance(1)
            else if (event.key === Qt.Key_Up) advance(-1)
            else if (event.key === Qt.Key_Escape) hub.send("contextClose")
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (selected >= 0 && actions[selected].enabled) hub.send("context", {id: actions[selected].id})
            } else return
            event.accepted = true
        }
        RoLabel {
            objectName: "commerceContextCaption"
            x: 12; y: theme.menuPadding; width: Math.max(0, parent.width - 24); height: theme.menuRowHeight
            text: context.info.name || "Player"; role: "caption"; font.weight: Font.DemiBold
            color: theme.titleTop
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        Rectangle { x: 8; y: theme.menuPadding+theme.menuRowHeight-1; width: Math.max(0,parent.width-16); height: 1; color: theme.divider }
        RoFlickable {
            id: contextList
            x: theme.menuPadding; y: theme.menuPadding+theme.menuRowHeight
            width: parent.width-2*x; height: Math.max(0,parent.height-y-theme.menuPadding)
            contentWidth: width; contentHeight: contextRows.height
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            Column {
                id: contextRows
                width: contextList.width - (contextList.contentHeight > contextList.height ? 10 : 0)
                Repeater {
                    model: context.actions
                    RoMenuRow {
                        required property var modelData
                        required property int index
                        objectName: "commerceContext"+modelData.id
                        width: contextRows.width; height: theme.menuRowHeight
                        label: modelData.label; enabled: modelData.enabled
                        selected: context.selected === index
                        pressed: contextMouse.pressed
                        MouseArea {
                            id: contextMouse
                            anchors.fill: parent; hoverEnabled: true
                            onEntered: context.selected = parent.index
                            onClicked: hub.send("context", {id: parent.modelData.id})
                        }
                    }
                }
            }
        }
    }

    Rectangle { id:ghost; parent:scaledUi; width:40; height:40; z:2000; visible:hub.dragging; color:theme.rowSelected; radius:5; opacity:0.85
        Image { anchors.centerIn:parent; width:32; height:32; smooth:uiState.smoothSprites; source:hub.dragItem.id?hub.icon(hub.dragItem):"" }
    }
    Rectangle { parent:scaledUi; anchors.fill:parent; visible:hub.pending!==null || !!hub.view.promptKind; z:2001; color:theme.modalScrim; property bool nativeInteractive:true; MouseArea { anchors.fill:parent } }
    RoFrame { parent:scaledUi; id:quantityDialog; objectName:"commerceQuantityDialog"; property bool nativeInteractive:true; visible:hub.pending!==null; z:2002; width:320; height:160; anchors.centerIn:parent
        showTitle:true
        onVisibleChanged: {
            if (!visible) return
            Qt.callLater(function() {
                if (!quantityDialog.visible) return
                quantity.forceActiveFocus()
                quantity.selectAll()
            })
        }
        Keys.onEscapePressed:hub.send("quantityCancel")
        titleLabel: moveTitle
        RoWindowTitle { id: moveTitle; text: hub.pending && hub.pending.to==="mail" ? "Attach items" : "Move items" }
        RoLabel {
            x: 16; y: 24; width: parent.width - 2*x; height: 36
            text: hub.pending ? hub.pending.item.name : ""
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        RoLabel {
            objectName: "commerceAvailableQuantity"
            x: 140; y: 66; height: 34; width: parent.width - x - 16
            role: "caption"; verticalAlignment: Text.AlignVCenter
            text: hub.pending ? "Available: " + hub.pending.item.count : ""
        }
        RoField { x:16; y:66; width:112; height:34; editing: quantity.activeFocus }
        TextInput { id:quantity; objectName:"commerceQuantity"; x:16+theme.textInset; y:66; width:112-2*theme.textInset; height:34; verticalAlignment:TextInput.AlignVCenter; clip:true; color:theme.ink; font.family:theme.fontFamily; font.pixelSize:12; selectionColor:theme.focus; selectedTextColor:theme.selectionText; selectByMouse:true; validator:IntValidator { bottom:1; top:hub.pending?Math.min(32767,hub.pending.item.count):1 } }
        Button { objectName:"commerceQuantityConfirm"; x:16; y:116; label:hub.pending && hub.pending.to==="mail"?"Attach":"Move"; primary:true; enabled:quantity.acceptableInput; onClicked:hub.send("quantityConfirm", {amount:Number(quantity.text)}) }
        Button { x:126; y:116; label:"Cancel"; onClicked:hub.send("quantityCancel") }
    }
    RoFrame { parent:scaledUi; property bool nativeInteractive:true; visible:!!hub.view.promptKind; z:2003; width:280; height:132; anchors.centerIn:parent
        focus:visible
        function reply(answer) {
            hub.send("prompt", {amount:answer, from:hub.view.promptKind, id:hub.view.promptId})
        }
        id: invitation
        Keys.onEscapePressed: invitation.reply(0)
        titleLabel: invitationTitle
        RoWindowTitle { id: invitationTitle; text: hub.view.promptKind==="guild" ? "Guild Invitation" : hub.view.promptKind==="alliance" ? "Guild Alliance" : "Friend Request" }
        RoField {
            x: 14; y: 28; width: parent.width-28; height: 52
            RoLabel {
                anchors.fill: parent; anchors.margins: theme.textInset
                text: hub.view.promptName || ""; wrapMode: Text.Wrap
                maximumLineCount: 2; elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            }
        }
        RoChromeButton { x:parent.width-18; y:3; width:14; height:12; label:"X"; titleControl:true
            MouseArea { anchors.fill:parent; onClicked:invitation.reply(0) }
        }
        Repeater { model:["Accept","Decline"]
            Button {
                required property string modelData
                required property int index
                objectName: index===0 ? "commercePromptAccept" : "commercePromptDecline"
                x: index===0 ? 26 : 162; y: 94; width: 92
                label: modelData; primary: index===0
                onClicked: invitation.reply(index===0 ? 1 : 0)
            }
        }
    }
}
