import QtQuick 2.15

Item {
    id: root
    RoTheme { id: theme }
    RoGuild { }
    RoCommerce { uiScale: root.uiScale }
    width: parent ? parent.width : 1280
    height: parent ? parent.height : 720
    property bool loginCaretVisible: true
    property real uiScale: Math.max(0.5, uiState.uiScale || 1.0)

    function objectOrEmpty(value) {
        return value || ({})
    }

    function rgbaColor(red, green, blue, alpha) {
        return Qt.rgba(red / 255.0, green / 255.0, blue / 255.0, Math.max(0.0, Math.min(1.0, alpha)))
    }

    function chatChromeOpacity(chatUi) {
        const focused = !!(chatUi && chatUi.focused)
        const percent = focused
            ? ((chatUi && chatUi.windowOpacityPercent) || 84)
            : ((chatUi && chatUi.idleOpacityPercent) || 45)
        return Math.max(0.2, Math.min(1.0, percent / 100.0))
    }

    function clampValue(value, minValue, maxValue) {
        if (maxValue < minValue) {
            return minValue
        }
        return Math.max(minValue, Math.min(maxValue, value))
    }

    function clampOverlayX(x, overlayWidth) {
        return clampValue(x, 0, root.width - overlayWidth)
    }

    function clampOverlayY(y, overlayHeight) {
        return clampValue(y, 0, root.height - overlayHeight)
    }

    function itemIconSource(itemId, identified) {
        if (!(itemId > 0)) {
            return ""
        }
        let source = "image://openmidgard/item/" + itemId
        if (identified !== undefined) {
            source += "?identified=" + (identified ? "1" : "0")
        }
        return source
    }

    function collectionImageSource(itemId, identified) {
        if (!(itemId > 0)) {
            return ""
        }
        let source = "image://openmidgard/collection/" + itemId
        if (identified !== undefined) {
            source += "?identified=" + (identified ? "1" : "0")
        }
        return source
    }

    function illustImageSource(itemId) {
        return itemId > 0 ? "image://openmidgard/illust/" + itemId : ""
    }

    function isHexDigit(ch) {
        return (ch >= "0" && ch <= "9")
            || (ch >= "a" && ch <= "f")
            || (ch >= "A" && ch <= "F")
    }

    function escapeHtml(text) {
        return String(text)
            .replace(/&/g, "&amp;")
            .replace(/</g, "&lt;")
            .replace(/>/g, "&gt;")
            .replace(/\"/g, "&quot;")
            .replace(/'/g, "&#39;")
    }

    function roColorTextToRichText(text) {
        if (!text) {
            return ""
        }

        let out = "<span style=\"color:#1c1914\">"
        let currentColor = "2a261f"
        for (let index = 0; index < text.length; ++index) {
            const ch = text[index]
            if (ch === "^" && index + 6 < text.length) {
                let isColor = true
                for (let colorIndex = 1; colorIndex <= 6; ++colorIndex) {
                    if (!isHexDigit(text[index + colorIndex])) {
                        isColor = false
                        break
                    }
                }
                if (isColor) {
                    currentColor = text.substring(index + 1, index + 7)
                    out += "</span><span style=\"color:#" + currentColor + "\">"
                    index += 6
                    continue
                }
            }

            if (ch === "\r") {
                continue
            }
            if (ch === "\n") {
                out += "<br>"
                continue
            }

            out += escapeHtml(ch === "_" ? " " : ch)
        }

        out += "</span>"
        return out
    }

    function skillIconSource(skillId) {
        return skillId > 0 ? "image://openmidgard/skill/" + skillId : ""
    }

    function statusIconSource(statusType) {
        if (statusType === undefined || statusType === null || statusType < 0) {
            return ""
        }
        return "image://openmidgard/status/" + statusType
    }

    function formatStatusDuration(remainingMs) {
        var totalSeconds = Math.max(0, Math.ceil((remainingMs || 0) / 1000))
        var seconds = totalSeconds % 60
        var totalMinutes = Math.floor(totalSeconds / 60)
        var hours = Math.floor(totalMinutes / 60)
        var minutes = totalMinutes % 60

        if (hours > 0) {
            return hours + ":" + ("0" + minutes).slice(-2) + ":" + ("0" + seconds).slice(-2)
        }
        return totalMinutes + ":" + ("0" + seconds).slice(-2)
    }

    function statusTooltipText(statusData) {
        if (!statusData) {
            return ""
        }
        if (statusData.timed) {
            return (statusData.name || "") + "\n" + formatStatusDuration(statusData.remainingMs || 0) + " remaining"
        }
        return (statusData.name || "") + "\nActive"
    }

    function statusExpiryTintFraction(statusData) {
        if (!statusData || !statusData.timed) {
            return 0
        }
        var remainingMs = Math.max(0, statusData.remainingMs || 0)
        if (remainingMs >= 60000) {
            return 0
        }
        return 1 - (remainingMs / 60000)
    }

    function equipPreviewSource() {
        const revision = uiState.equipData.previewRevision || "0"
        return "image://openmidgard/equippreview?rev=" + revision
    }

    function makeCharPanelButtonsKey() {
        var buttons = uiState && uiState.makeCharButtons ? uiState.makeCharButtons : []
        var key = ""
        for (var i = 0; i < buttons.length; ++i) {
            key += (buttons[i].id || i) + ":" + (buttons[i].pressed ? "1" : "0") + ";"
        }
        return key
    }

    function charSelectPanelKey() {
        var details = uiState && uiState.charSelectSelectedDetails ? uiState.charSelectSelectedDetails : {}
        return details.imageRevision || "0"
    }

    Timer {
        interval: 500
        running: uiState.loginPanelVisible || uiState.makeCharVisible
        repeat: true
        onTriggered: root.loginCaretVisible = !root.loginCaretVisible
    }
    Image {
        anchors.fill: parent
        visible: source !== ""
        fillMode: Image.Stretch
        smooth: false
        cache: false
        source: (uiState.loginPanelVisible
            || uiState.serverSelectVisible
            || uiState.charSelectVisible
            || uiState.makeCharVisible
            || uiState.loadingVisible)
            ? "image://openmidgard/wallpaper?rev=" + encodeURIComponent(uiState.wallpaperRevision || "none")
            : ""
    }

    Repeater {
        model: uiState.anchors

        delegate: Item {
            required property var modelData
            property bool isPartyHpBar: modelData.kind === "partyHpBar"
            property bool isUiTooltip: modelData.kind === "uiTooltip"
            property bool hasEmblem: !!modelData.emblemSource
            property bool hasGuild: !!modelData.guildText
            property int nameplateTextHeight: Math.max(1, Math.ceil(label.implicitHeight)) + (hasGuild ? 2 + Math.ceil(guildLabel.implicitHeight) : 0)
            property int emblemExtent: hasEmblem && hasGuild ? nameplateTextHeight : 0
            property int emblemSlot: emblemExtent > 0 ? emblemExtent + 6 : 0
            property int bubblePaddingX: modelData.showBubble === false ? 0 : (modelData.paddingX || 12)
            property int bubblePaddingY: modelData.showBubble === false ? 0 : (modelData.paddingY || 8)
            property int maxTextWidth: isUiTooltip
                ? Math.max(1, Math.min(modelData.maxTextWidth || root.width, root.width - bubblePaddingX - 16))
                : (modelData.maxTextWidth || 0)
            property bool wrapText: isUiTooltip || modelData.wrap === true
            property int textWidth: {
                const measured = Math.max(1, Math.ceil(isUiTooltip ? tooltipMetrics.advanceWidth : Math.max(label.implicitWidth || 1, hasGuild ? guildRow.width : 0) + emblemSlot))
                return maxTextWidth > 0 ? Math.min(maxTextWidth, measured) : measured
            }
            property int anchorX: modelData.centerX !== undefined
                ? Math.round((modelData.centerX || 0) - width / 2)
                : (modelData.x || 0)
            property int anchorY: modelData.bottomY !== undefined
                ? Math.round((modelData.bottomY || 0) - height)
                : (modelData.y || 0)
            x: root.clampOverlayX(anchorX, width)
            y: root.clampOverlayY(anchorY, height)
            z: isPartyHpBar ? -1 : (modelData.z || 2000)
            width: isPartyHpBar ? (modelData.width || 60) : (textWidth + bubblePaddingX)
            height: isPartyHpBar ? (modelData.height || 5) : (nameplateTextHeight + bubblePaddingY)

            TextMetrics {
                id: tooltipMetrics
                text: modelData.text || ""
                font: label.font
            }

            Rectangle {
                visible: parent.isPartyHpBar
                anchors.fill: parent
                color: "#000000"
                Rectangle {
                    anchors.fill:parent; anchors.margins:modelData.border || 1; color:"#ffffff"
                    Rectangle {
                        height:parent.height
                        width:Math.floor(parent.width*Math.max(0,Math.min(1,(modelData.currentHp||0)/Math.max(1,modelData.maxHp||0))))
                        color:(modelData.currentHp||0)*4<(modelData.maxHp||0)?"#dc2020":"#30c030"
                    }
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: modelData.radius || 6
                color: modelData.kind === "uiTooltip" ? theme.tooltipBackground : modelData.background
                visible: !parent.isPartyHpBar && modelData.showBubble !== false
                border.width: 1
                border.color: modelData.borderColor || theme.tooltipBorder
            }

            Image {
                objectName: "hoverGuildEmblem"
                visible: parent.emblemExtent > 0
                x: Math.floor(parent.bubblePaddingX / 2)
                y: Math.floor(parent.bubblePaddingY / 2)
                width: parent.emblemExtent
                height: parent.emblemExtent
                source: modelData.emblemSource || ""
                smooth: false
            }

            Item {
                id: guildRow
                visible: parent.hasGuild
                width: Math.ceil(guildLabel.implicitWidth)
                height: Math.ceil(guildLabel.implicitHeight)
                x: parent.emblemSlot + Math.round((parent.width - parent.emblemSlot - width) / 2)
                y: Math.floor(parent.bubblePaddingY / 2) + Math.ceil(label.implicitHeight) + 2

                Text {
                    id: guildLabel
                    objectName: "hoverGuildName"
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.guildText || ""
                    color: modelData.foreground
                    font: label.font
                    horizontalAlignment: Text.AlignHCenter
                }
            }

            Text {
                id: label
                objectName: "hoverPlayerName"
                x: Math.floor(parent.bubblePaddingX / 2) + parent.emblemSlot
                y: Math.floor(parent.bubblePaddingY / 2)
                width: parent.textWidth - parent.emblemSlot
                text: modelData.text
                visible: !parent.isPartyHpBar
                color: modelData.foreground
                font.family: theme.fontFamily
                font.pixelSize: modelData.fontPixelSize || 14
                font.bold: modelData.bold !== false
                wrapMode: parent.wrapText ? Text.Wrap : Text.NoWrap
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    RoFrame {
        objectName: "npcRechargeGauge"
        showTitle: false
        showShadow: false
        z: 1500
        x: uiState.rechargeGaugeX
        y: uiState.rechargeGaugeY
        width: uiState.rechargeGaugeWidth
        height: uiState.rechargeGaugeHeight
        visible: uiState.rechargeGaugeVisible
        Rectangle {
            x: 1
            y: 1
            width: parent.width - 2
            height: parent.height - 2
            radius: 2
            color: theme.fieldFill
        }

        Rectangle {
            x: 1
            y: 1
            width: Math.max(0, (parent.width - 2) * ((uiState.rechargeGaugeTotal || 0) > 0
                ? (uiState.rechargeGaugeAmount || 0) / uiState.rechargeGaugeTotal : 0))
            height: parent.height - 2
            radius: 2
            color: theme.focus
        }
    }



    Item {
        id: uiLayer
        x: 0
        y: 0
        width: root.uiScale > 0 ? root.width / root.uiScale : root.width
        height: root.uiScale > 0 ? root.height / root.uiScale : root.height
        scale: root.uiScale
        transformOrigin: Item.TopLeft

        RoLoading {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 24
            width: Math.max(0, Math.min(540, parent.width - 32))
            visible: uiState.loadingVisible
            title: uiState.loadingProgress > 0 ? "Entering world" : "Please wait"
            message: uiState.loadingMessage
            progress: uiState.loadingProgress
            z: 90
        }

    Repeater {
        model: uiState.notifications

        delegate: RoFrame {
            required property var modelData
            showTitle: false
            x: modelData.x
            y: modelData.y
            width: modelData.width
            height: modelData.height

            Rectangle {
                width: 3
                height: parent.height
                color: modelData.accent
            }

            Text {
                anchors.centerIn: parent
                text: modelData.title
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 18
                font.bold: true
            }
        }
    }

    RoFrame {
        z: 5000
        showTitle: false
        x: uiState.npcMenuX
        y: uiState.npcMenuY
        width: uiState.npcMenuWidth
        height: uiState.npcMenuHeight
        visible: uiState.npcMenuVisible
        Column {
            x: 10
            y: 10
            width: parent.width - 20
            spacing: 0

            Repeater {
                model: uiState.npcMenuOptions

                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    width: parent.width
                    height: 18
                    color: index === uiState.npcMenuSelectedIndex
                        ? theme.rowSelected
                        : (index === uiState.npcMenuHoverIndex ? theme.rowHover : "transparent")
                    border.width: (index === uiState.npcMenuSelectedIndex || index === uiState.npcMenuHoverIndex) ? 1 : 0
                    border.color: theme.focus

                    Rectangle {
                        width: index === uiState.npcMenuSelectedIndex ? 3 : 0
                        height: parent.height
                        color: theme.focus
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 8
                        text: modelData
                        textFormat: Text.RichText
                        font.family: theme.fontFamily
                        font.pixelSize: 12
                        clip: true
                    }
                }
            }
        }

        Repeater {
            model: uiState.npcMenuButtons

            delegate: RoTextButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.npcMenuX
                y: (modelData.y || 0) - uiState.npcMenuY
                width: modelData.width || 0
                height: modelData.height || 0
                pressed: modelData.pressed || false
                label: modelData.label || ""
            }
        }
    }

    Item {
        id: sayDialogBackLayer
        anchors.fill: parent
    }

    RoFrame {
        id: sayDialog
        readonly property bool overlapsChat: chatWindowChrome.visible
            && x < chatWindowChrome.x + chatWindowChrome.width && x + width > chatWindowChrome.x
            && y < chatWindowChrome.y + chatWindowChrome.height && y + height > chatWindowChrome.y
        parent: uiState.sayDialogAboveChat && overlapsChat ? sayDialogFrontLayer : sayDialogBackLayer
        showTitle: false
        x: uiState.sayDialogX
        y: uiState.sayDialogY
        width: uiState.sayDialogWidth
        height: uiState.sayDialogHeight
        visible: uiState.sayDialogVisible
        RoSourceScrollBar {
            id: sayScrollBar
            arrowPrefix: "sayDialogScroll"
            shown: !!uiState.sayDialogScroll.track
            trackBounds: uiState.sayDialogScroll.track || ({})
            thumbBounds: uiState.sayDialogScroll.thumb || ({})
            upBounds: uiState.sayDialogScroll.up || ({})
            downBounds: uiState.sayDialogScroll.down || ({})
        }
        Text {
            x: 10
            y: 10
            width: Math.max(0, parent.width - 20 - (sayScrollBar.shown ? sayScrollBar.width : 0))
            height: Math.max(0, parent.height - 40)
            text: uiState.sayDialogText
            textFormat: Text.RichText
            font.family: theme.fontFamily
            font.pixelSize: 12
            wrapMode: Text.NoWrap
            lineHeightMode: Text.FixedHeight
            lineHeight: 14
            clip: true
            verticalAlignment: Text.AlignTop
        }

        RoTextButton {
            x: (uiState.sayDialogActionButton.x || 0) - uiState.sayDialogX
            y: (uiState.sayDialogActionButton.y || 0) - uiState.sayDialogY
            width: uiState.sayDialogActionButton.width || 0
            height: uiState.sayDialogActionButton.height || 0
            visible: uiState.sayDialogActionButton.visible || false
            pressed: uiState.sayDialogActionButton.pressed || false
            hovered: uiState.sayDialogActionButton.hovered || false
            label: uiState.sayDialogActionButton.label || ""
        }
    }

    RoFrame {
        z: 5000
        showTitle: false
        x: uiState.npcInputX
        y: uiState.npcInputY
        width: uiState.npcInputWidth
        height: uiState.npcInputHeight
        visible: uiState.npcInputVisible
        Text {
            x: 10
            y: 9
            width: parent.width - 20
            text: uiState.npcInputLabel
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 12
        }

        RoField {
            x: 10
            y: 26
            width: parent.width - 20
            height: 22
            editing: true

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 12
                text: (uiState.npcInputText || "").length > 0
                    ? uiState.npcInputText
                    : (uiState.npcInputPlaceholder || "")
                color: (uiState.npcInputText || "").length > 0 ? theme.ink : theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 12
                elide: Text.ElideRight
            }
        }

        Repeater {
            model: uiState.npcInputButtons

            delegate: RoTextButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.npcInputX
                y: (modelData.y || 0) - uiState.npcInputY
                width: modelData.width || 0
                height: modelData.height || 0
                pressed: modelData.pressed || false
                label: modelData.label || ""
            }
        }
    }

    RoFrame {
        objectName: "disconnectChooser"
        showTitle: false
        x: uiState.chooseMenuX
        y: uiState.chooseMenuY
        width: uiState.chooseMenuWidth
        height: uiState.chooseMenuHeight
        visible: uiState.chooseMenuVisible
        Repeater {
            model: uiState.chooseMenuOptions

            delegate: Rectangle {
                required property int index
                required property var modelData
                objectName: "disconnectChooserRow" + index
                x: (parent.width - 221) / 2
                y: 12 + index * 23
                width: 221
                height: 20
                radius: theme.buttonRadius
                color: index === uiState.chooseMenuPressedIndex
                    ? theme.buttonPressed
                    : (index === uiState.chooseMenuSelectedIndex ? theme.rowSelected : theme.button)
                border.width: 1
                border.color: index === uiState.chooseMenuSelectedIndex ? theme.focus : theme.buttonBorder

                Text {
                    anchors.centerIn: parent
                    text: modelData
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 12
                }
            }
        }
    }

    RoFrame {
        x: uiState.itemShopX
        y: uiState.itemShopY
        width: uiState.itemShopWidth
        height: uiState.itemShopHeight
        visible: uiState.itemShopVisible
        Text {
            x: 12
            y: 2
            text: uiState.itemShopData.title || uiState.itemShopTitle
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Rectangle {
            x: 8
            y: 22
            width: parent.width - 16
            height: parent.height - 34
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder

            Column {
                x: 1
                y: 1
                width: parent.width - 2
                spacing: 0

                Rectangle {
                    width: parent.width
                    height: 18
                    color: theme.rowAlt

                    Text {
                        x: 26
                        y: 2
                        width: (uiState.itemShopData.showQuantity || false) ? 160 : (parent.width - 110)
                        text: uiState.itemShopData.nameLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                    }

                    Text {
                        x: 190
                        y: 2
                        width: 38
                        visible: uiState.itemShopData.showQuantity || false
                        text: uiState.itemShopData.quantityLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        x: parent.width - 80
                        y: 2
                        width: 74
                        text: uiState.itemShopData.priceLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                    }
                }

                Repeater {
                    model: uiState.itemShopRows

                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        objectName: "npcShopSourceRow_" + index
                        width: parent.width
                        height: 18
                        color: modelData.selected ? theme.rowSelected : (modelData.hover ? theme.rowHover : "transparent")

                        Rectangle {
                            width: modelData.selected ? 3 : 0
                            height: parent.height
                            color: theme.focus
                        }

                        Image {
                            x: 4
                            y: 1
                            width: 16
                            height: 16
                            fillMode: Image.PreserveAspectFit
                            smooth: false
                            cache: false
                            source: (modelData.itemId || 0) > 0
                                ? root.itemIconSource(modelData.itemId || 0, modelData.identified)
                                : ""
                            visible: source !== ""
                        }

                        Text {
                            x: 24
                            y: 2
                            width: (uiState.itemShopData.showQuantity || false) ? 160 : (parent.width - 110)
                            text: modelData.name
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        Text {
                            x: 188
                            y: 2
                            width: 38
                            visible: uiState.itemShopData.showQuantity || false
                            text: modelData.quantity
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Text {
                            x: parent.width - 76
                            y: 2
                            width: 70
                            objectName: "npcShopSourcePrice_" + index
                            text: modelData.price
                            color: theme.titleBottom
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }
            }
        }
    }

    RoFrame {
        x: uiState.itemPurchaseX
        y: uiState.itemPurchaseY
        width: uiState.itemPurchaseWidth
        height: uiState.itemPurchaseHeight
        visible: uiState.itemPurchaseVisible
        Text {
            x: 12
            y: 2
            text: uiState.itemPurchaseData.title || ""
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Rectangle {
            x: 8
            y: 22
            width: parent.width - 16
            height: parent.height - y - (uiState.itemPurchaseData.listBottomMargin || 58)
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder

            Column {
                x: 1
                y: 1
                width: parent.width - 2
                spacing: 0

                Rectangle {
                    width: parent.width
                    height: 18
                    color: theme.rowAlt

                    Text {
                        x: 4
                        y: 2
                        text: uiState.itemPurchaseData.nameLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                    }

                    Text {
                        x: 78
                        y: 2
                        width: 32
                        text: uiState.itemPurchaseData.quantityLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        x: parent.width - 108
                        y: 2
                        width: 100
                        text: uiState.itemPurchaseData.amountLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                    }
                }

                Repeater {
                    model: uiState.itemPurchaseRows

                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        objectName: "npcShopBuyDealRow_" + index
                        width: parent.width
                        height: 18
                        color: modelData.selected ? theme.rowSelected : (modelData.hover ? theme.rowHover : "transparent")

                        Rectangle {
                            width: modelData.selected ? 3 : 0
                            height: parent.height
                            color: theme.focus
                        }

                        Text {
                            x: 4
                            y: 2
                            width: 70
                            text: modelData.name
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        Text {
                            x: 78
                            y: 2
                            width: 32
                            text: modelData.quantity
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Text {
                            x: parent.width - 108
                            y: 2
                            width: 100
                            objectName: "npcShopBuyAmount_" + index
                            text: modelData.cost
                            color: theme.titleBottom
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }
            }
        }

        Text {
            x: 10
            y: uiState.itemPurchaseData.totalTop || parent.height - 75
            text: uiState.itemPurchaseData.totalLabel || ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 11
        }

        Text {
            x: 90
            y: uiState.itemPurchaseData.totalTop || parent.height - 75
            width: 138
            objectName: "npcShopBuyTotal"
            text: uiState.itemPurchaseTotal
            color: theme.titleBottom
            font.family: theme.fontFamily
            font.pixelSize: 11
            horizontalAlignment: Text.AlignRight
        }

        Text {
            x: 10
            y: uiState.itemPurchaseData.balanceTop || 0
            text: uiState.itemPurchaseData.balanceLabel || ""
            visible: text.length > 0
            color: theme.titleBottom
            font.family: theme.fontFamily
            font.pixelSize: 11
        }

        Repeater {
            model: uiState.itemPurchaseButtons

            delegate: RoTextButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.itemPurchaseX
                y: (modelData.y || 0) - uiState.itemPurchaseY
                width: modelData.width || 0
                height: modelData.height || 0
                pressed: modelData.pressed || false
                hovered: modelData.hot || false
                label: modelData.label || ""
                labelSize: 12
                labelBold: false
            }
        }
    }

    RoFrame {
        x: uiState.itemSellX
        y: uiState.itemSellY
        width: uiState.itemSellWidth
        height: uiState.itemSellHeight
        visible: uiState.itemSellVisible
        Text {
            x: 12
            y: 2
            text: uiState.itemSellData.title || ""
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Rectangle {
            x: 8
            y: 22
            width: parent.width - 16
            height: parent.height - 80
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder

            Column {
                x: 1
                y: 1
                width: parent.width - 2
                spacing: 0

                Rectangle {
                    width: parent.width
                    height: 18
                    color: theme.rowAlt

                    Text {
                        x: 4
                        y: 2
                        text: uiState.itemSellData.nameLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                    }

                    Text {
                        x: 78
                        y: 2
                        width: 32
                        text: uiState.itemSellData.quantityLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        x: parent.width - 108
                        y: 2
                        width: 100
                        text: uiState.itemSellData.amountLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                    }
                }

                Repeater {
                    model: uiState.itemSellRows

                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        objectName: "npcShopSellDealRow_" + index
                        width: parent.width
                        height: 18
                        color: modelData.selected ? theme.rowSelected : (modelData.hover ? theme.rowHover : "transparent")

                        Rectangle {
                            width: modelData.selected ? 3 : 0
                            height: parent.height
                            color: theme.focus
                        }

                        Text {
                            x: 4
                            y: 2
                            width: 70
                            text: modelData.name
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        Text {
                            x: 78
                            y: 2
                            width: 32
                            text: modelData.quantity
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Text {
                            x: parent.width - 108
                            y: 2
                            width: 100
                            objectName: "npcShopSellAmount_" + index
                            text: modelData.gain
                            color: theme.titleBottom
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }
            }
        }

        Text {
            x: 10
            y: parent.height - 75
            objectName: "npcShopSellTotalLabel"
            text: uiState.itemSellData.totalLabel || ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 11
        }

        Text {
            x: 90
            y: parent.height - 75
            width: 138
            objectName: "npcShopSellTotal"
            text: uiState.itemSellTotal
            color: theme.titleBottom
            font.family: theme.fontFamily
            font.pixelSize: 11
            horizontalAlignment: Text.AlignRight
        }

        Repeater {
            model: uiState.itemSellButtons

            delegate: RoTextButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.itemSellX
                y: (modelData.y || 0) - uiState.itemSellY
                width: modelData.width || 0
                height: modelData.height || 0
                pressed: modelData.pressed || false
                hovered: modelData.hot || false
                label: modelData.label || ""
                labelSize: 12
                labelBold: false
            }
        }
    }

    RoFrame {
        showTitle: false
        x: uiState.shortCutX
        y: uiState.shortCutY
        width: uiState.shortCutWidth
        height: uiState.shortCutHeight
        visible: uiState.shortCutVisible
        clip: true
        Repeater {
            model: uiState.shortCutSlots

            delegate: Rectangle {
                required property int index
                required property var modelData
                x: 5 + modelData.column * 29
                y: 4 + modelData.row * 29
                width: 24
                height: 24
                color: modelData.hover ? theme.rowHover : theme.fieldFill
                border.width: 1
                border.color: modelData.hover ? theme.focus : (modelData.isSkill ? theme.titleBottom : theme.buttonBorder)
                radius: theme.buttonRadius

                Image {
                    id: shortCutIcon
                    anchors.fill: parent
                    anchors.margins: 1
                    fillMode: Image.PreserveAspectFit
                    smooth: false
                    source: modelData.isSkill
                        ? root.skillIconSource(modelData.skillId || 0)
                        : root.itemIconSource(modelData.itemId || 0)
                    visible: modelData.occupied && source !== ""
                }

                Text {
                    anchors.centerIn: parent
                    width: parent.width - 4
                    text: modelData.occupied ? (modelData.isSkill ? "S" : "I") : ""
                    visible: !shortCutIcon.visible
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 2
                    anchors.bottom: parent.bottom
                    text: modelData.count > 0 ? modelData.count : ""
                    color: "#ffffff"
                    font.family: theme.fontFamily
                    font.pixelSize: 9
                    font.bold: true
                    style: Text.Outline
                    styleColor: "#000000"
                }
            }
        }

        Rectangle {
            x: parent.width - 24
            y: 5
            width: 18
            height: 18
            radius: 3
            visible: uiState.shortCutRows < 3
            color: theme.button
            border.width: 1
            border.color: theme.buttonBorder
            Text {
                anchors.centerIn: parent
                text: "+"
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 15
                font.bold: true
            }
        }

        Rectangle {
            x: parent.width - 24
            y: (uiState.shortCutRows - 1) * 29 + 5
            width: 18
            height: 18
            radius: 3
            visible: uiState.shortCutRows > 1
            color: theme.button
            border.width: 1
            border.color: theme.buttonBorder
            Text {
                anchors.centerIn: parent
                text: "−"
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 15
                font.bold: true
            }
        }
    }

    RoBasicInfo {
        x: uiState.basicInfoX
        y: uiState.basicInfoY
        width: uiState.basicInfoWidth
        height: uiState.basicInfoHeight
        visible: uiState.basicInfoVisible
        mini: uiState.basicInfoMini
        info: uiState.basicInfoData
    }

    RoStatus {
        x: uiState.statusX; y: uiState.statusY
        width: uiState.statusWidth; height: uiState.statusHeight
        visible: uiState.statusVisible
        mini: uiState.statusMini
        info: uiState.statusData
    }

    RoFrame {
        showTitle: false
        showShadow: false
        id: chatWindowChrome
        objectName: "chatWindowPanel"
        x: uiState.chatWindowX
        y: uiState.chatWindowY
        width: uiState.chatWindowWidth
        height: uiState.chatWindowHeight
        visible: uiState.chatWindowVisible
        readonly property var chatUi: uiState.chatWindowUi || ({})
        readonly property var scrollBar: uiState.chatWindowScrollBar || ({})
        readonly property bool scrollBarVisible: scrollBar.visible || false
        readonly property int scrollBarWidth: scrollBarVisible ? 8 : 0
        readonly property int scrollBarGap: scrollBarVisible ? 4 : 0
        readonly property int chatFontSize: chatUi.fontPixelSize || 13
        opacity: root.chatChromeOpacity(chatUi)
        Behavior on opacity {
            NumberAnimation {
                duration: 160
                easing.type: Easing.InOutQuad
            }
        }
        Rectangle {
            x: 1; y: 0; width: parent.width - 2; height: 16
            visible: chatWindowChrome.chatUi.expanded !== false
            radius: 4; color: theme.titleTop; border.width: 0
        }
        Rectangle {
            x: 5; y: 16; width: parent.width - 8; height: 1
            visible: chatWindowChrome.chatUi.expanded !== false
            color: theme.focus
        }
        Item {
            width: parent.width; height: 16
            visible: chatWindowChrome.chatUi.expanded !== false
            Repeater {
                model: chatWindowChrome.chatUi.tabs || []
                delegate: RoTabButton {
                    required property var modelData
                    objectName: "sourceChatTab" + modelData.id
                    clip: true
                    x: modelData.x || 0; y: modelData.y || 0
                    width: modelData.width || 0; height: modelData.height || 0
                    selected: modelData.active; label: modelData.label; labelSize: 12
                }
            }
        }
        RoChromeButton {
            readonly property var bounds: (chatWindowChrome.chatUi.sourceRects || {}).gear || ({})
            x: bounds.x || 0; y: bounds.y || 0
            width: bounds.width || 0; height: bounds.height || 0
            visible: chatWindowChrome.chatUi.expanded !== false
            pressed: parent.chatUi.configVisible || false
            icon: "option"; labelSize: 12; labelBold: false; labelFont: "Segoe UI Symbol"
        }

        RoChromeButton {
            readonly property var bounds: (chatWindowChrome.chatUi.sourceRects || {}).stick || ({})
            objectName: "chatDetachButton"
            x: bounds.x || 0; y: bounds.y || 0
            width: bounds.width || 0; height: bounds.height || 0
            visible: chatWindowChrome.chatUi.expanded !== false
            icon: "minimize"
        }
        RoChromeButton {
            readonly property var bounds: (chatWindowChrome.chatUi.sourceRects || {}).battleOption || ({})
            objectName: "chatBattleOptionsButton"
            x: bounds.x || 0; y: bounds.y || 0; width: bounds.width || 0; height: bounds.height || 0
            visible: chatWindowChrome.chatUi.expanded !== false
            icon: "option"
        }
        RoChatContent {
            x: 0; y: 0; width: parent.width; height: parent.height
            fontPixelSize: chatWindowChrome.chatFontSize
            sourceRects: chatWindowChrome.chatUi.sourceRects || ({})
            expanded: chatWindowChrome.chatUi.expanded !== false
        }
    }

    Item {
        id: sayDialogFrontLayer
        anchors.fill: parent
    }

    Rectangle {
        id: sourceChatCombo
        objectName: loginCombo ? "sourceLoginProviderCombo" : emblemCombo ? "sourceGuildEmblemCombo" : guildCombo ? "sourceGuildRankCombo"
            : optionCombo ? "sourceOptionSkinCombo" : "sourceChatCombo"
        readonly property bool optionCombo: uiState.optionVisible && !!uiState.optionData.sourceCombo
        readonly property bool emblemCombo: !!uiState.guildWindow.visible && !!uiState.guildWindow.emblemChooser
        readonly property bool guildCombo: !!uiState.guildWindow.visible && !!uiState.guildWindow.rankChooser
        readonly property bool loginCombo: uiState.loginPanelVisible && !!uiState.loginPanelLabels.providerCombo
        readonly property var combo: (loginCombo ? uiState.loginPanelLabels.providerCombo : emblemCombo ? uiState.guildWindow.emblemChooser : guildCombo ? uiState.guildWindow.rankChooser
            : optionCombo ? uiState.optionData.sourceCombo : uiState.chatWindowUi.sourceCombo) || ({})
        readonly property var bounds: combo.bounds || ({})
        x: bounds.x || 0
        y: bounds.y || 0
        width: bounds.width || 0
        height: bounds.height || 0
        visible: (loginCombo || emblemCombo || guildCombo || optionCombo || uiState.chatWindowVisible) && !!combo.rows
        z: 2000
        color: "white"
        clip: true
        Repeater {
            model: sourceChatCombo.combo.rows || []
            delegate: Rectangle {
                required property var modelData
                required property int index
                y: index * 16
                width: sourceChatCombo.width - sourceChatComboRail.width
                height: 16
                color: index === sourceChatCombo.combo.selection ? "#32c8c8" : "white"
                Text {
                    x: 2
                    width: parent.width - 2
                    height: parent.height
                    clip: true
                    text: parent.modelData
                    textFormat: Text.PlainText
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 12
                }
            }
        }
        RoSourceScrollBar {
            id: sourceChatComboRail
            shown: !!sourceChatCombo.combo.track
            trackBounds: sourceChatCombo.combo.track || ({})
            thumbBounds: sourceChatCombo.combo.thumb || ({})
            upBounds: sourceChatCombo.combo.up || ({})
            downBounds: sourceChatCombo.combo.down || ({})
            arrowPrefix: sourceChatCombo.emblemCombo ? "sourceGuildEmblemComboScroll"
                : sourceChatCombo.guildCombo ? "sourceGuildRankComboScroll"
                : sourceChatCombo.optionCombo ? "sourceOptionSkinComboScroll" : "sourceChatComboScroll"
        }
    }

    RoFrame {
        showTitle: false
        visible: uiState.chatWindowVisible && (uiState.chatWindowUi.configVisible || false)
        x: uiState.chatWindowUi.configX || 0
        y: uiState.chatWindowUi.configY || 0
        width: uiState.chatWindowUi.configWidth || 0
        height: uiState.chatWindowUi.configHeight || 0
        Rectangle {
            x: 1
            y: 1
            width: parent.width - 2
            height: 42
            radius: 7
            color: theme.titleBottom
        }

        Rectangle {
            x: 8
            y: 42
            width: parent.width - 16
            height: 1
            color: theme.focus
        }

        Text {
            x: 14
            y: 12
            text: "Chat Settings"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: 17
            font.bold: true
        }

        Text {
            x: 14
            y: 50
            text: "Tabs"
            color: theme.ink
            font.family: "Segoe UI"
            font.pixelSize: 12
            font.bold: true
        }

        Column {
            x: 12
            y: 72
            width: 92
            spacing: 6

            Repeater {
                model: uiState.chatWindowUi.tabs || []

                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    height: 28
                    radius: theme.buttonRadius
                    color: modelData.active ? theme.rowSelected : theme.button
                    border.width: 1
                    border.color: theme.buttonBorder

                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: theme.ink
                        font.family: "Segoe UI"
                        font.pixelSize: 12
                        font.bold: modelData.active
                    }
                }
            }
        }

        Text {
            x: 120
            y: 50
            text: "Font"
            color: theme.ink
            font.family: "Segoe UI"
            font.pixelSize: 12
            font.bold: true
        }

        Rectangle {
            x: 120
            y: 72
            width: parent.width - 132
            height: 28
            radius: 8
            color: theme.button
            border.width: 1
            border.color: theme.buttonBorder
        }

        Text {
            x: 132
            y: 79
            text: "Size " + (uiState.chatWindowUi.fontPixelSize || 13)
            color: theme.ink
            font.family: "Segoe UI"
            font.pixelSize: 12
            font.bold: true
        }

        RoTextButton {
            x: parent.width - 76
            y: 72
            width: 28
            height: 28
            label: "-"
            labelSize: 16
            labelBold: true
        }

        RoTextButton {
            x: parent.width - 40
            y: 72
            width: 28
            height: 28
            label: "+"
            labelSize: 16
            labelBold: true
        }

        Text {
            x: 120
            y: 112
            text: "In focus"
            color: theme.ink
            font.family: "Segoe UI"
            font.pixelSize: 12
            font.bold: true
        }

        Rectangle {
            x: 120
            y: 128
            width: parent.width - 132
            height: 28
            radius: 8
            color: theme.button
            border.width: 1
            border.color: theme.buttonBorder
        }

        Text {
            x: 132
            y: 135
            text: (uiState.chatWindowUi.windowOpacityPercent || 84) + "%"
            color: theme.ink
            font.family: "Segoe UI"
            font.pixelSize: 12
            font.bold: true
        }

        Rectangle {
            x: 130
            y: 168
            width: parent.width - 152
            height: 8
            radius: 4
            color: theme.scrollTrack
            border.width: 0

            Rectangle {
                width: Math.max(8, parent.width * (((uiState.chatWindowUi.windowOpacityPercent || 84) - 20) / 80))
                height: parent.height
                radius: 4
                color: theme.focus
            }

            Rectangle {
                x: Math.max(0, Math.min(parent.width - 14, parent.width * (((uiState.chatWindowUi.windowOpacityPercent || 84) - 20) / 80) - 7))
                y: -5
                width: 14
                height: 18
                radius: 7
                color: theme.button
                border.width: 1
                border.color: theme.focus
            }
        }

        Text {
            x: 120
            y: 196
            text: "Not in focus"
            color: theme.ink
            font.family: "Segoe UI"
            font.pixelSize: 12
            font.bold: true
        }

        Rectangle {
            x: 120
            y: 212
            width: parent.width - 132
            height: 28
            radius: 8
            color: theme.button
            border.width: 1
            border.color: theme.buttonBorder
        }

        Text {
            x: 132
            y: 219
            text: (uiState.chatWindowUi.idleOpacityPercent || 45) + "%"
            color: theme.ink
            font.family: "Segoe UI"
            font.pixelSize: 12
            font.bold: true
        }

        Rectangle {
            x: 130
            y: 252
            width: parent.width - 152
            height: 8
            radius: 4
            color: theme.scrollTrack
            border.width: 0

            Rectangle {
                width: Math.max(8, parent.width * (((uiState.chatWindowUi.idleOpacityPercent || 45) - 20) / 80))
                height: parent.height
                radius: 4
                color: theme.focus
            }

            Rectangle {
                x: Math.max(0, Math.min(parent.width - 14, parent.width * (((uiState.chatWindowUi.idleOpacityPercent || 45) - 20) / 80) - 7))
                y: -5
                width: 14
                height: 18
                radius: 7
                color: theme.button
                border.width: 1
                border.color: theme.focus
            }
        }


    }

    RoFrame {
        x: uiState.minimapX
        y: uiState.minimapY
        width: uiState.minimapWidth
        height: uiState.minimapHeight
        visible: uiState.minimapVisible
        Rectangle {
            id: minimapMapFrame
            x: (uiState.minimapData.mapX || 0) - parent.x
            y: (uiState.minimapData.mapY || 0) - parent.y
            width: uiState.minimapData.mapWidth || 0
            height: uiState.minimapData.mapHeight || 0
            color: "#12161d"
            border.width: 1
            border.color: "#485060"
            clip: true

            Image {
                anchors.fill: parent
                fillMode: Image.Stretch
                smooth: false
                cache: false
                source: parent.visible ? ("image://openmidgard/minimap?rev=" + (uiState.minimapData.imageRevision || 0)) : ""
            }

            Repeater {
                model: uiState.minimapData.markers || []

                delegate: Rectangle {
                    required property var modelData
                    x: modelData.x - (uiState.minimapData.mapX || 0) - modelData.radius
                    y: modelData.y - (uiState.minimapData.mapY || 0) - (modelData.compass ? 1 : modelData.radius)
                    width: modelData.compass ? 8 : modelData.radius * 2 + 1
                    height: modelData.compass ? 2 : modelData.radius * 2 + 1
                    radius: modelData.compass ? 0 : width / 2
                    color: modelData.color
                    border.width: modelData.compass ? 0 : 1
                    border.color: theme.ink
                    Rectangle {
                        visible: parent.modelData.compass
                        x: 3
                        y: -3
                        width: 2
                        height: 8
                        color: parent.color
                    }
                }
            }

            Item {
                    property real headingDegrees: ((180 - (((uiState.minimapData.playerDirection || 0) % 8) * 45)) + 360) % 360

                    width: 19
                    height: 19
                visible: uiState.minimapData.playerVisible || false
                x: (uiState.minimapData.playerX || 0) - (uiState.minimapData.mapX || 0) - width / 2
                y: (uiState.minimapData.playerY || 0) - (uiState.minimapData.mapY || 0) - height / 2
                transformOrigin: Item.Center
                rotation: headingDegrees

                Canvas {
                    anchors.fill: parent
                    antialiasing: false

                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        ctx.fillStyle = "#ffffff"
                        ctx.strokeStyle = "#000000"
                        ctx.lineWidth = 1
                        ctx.beginPath()
                        ctx.moveTo(width / 2, 0.5)
                        ctx.lineTo(width - 1.5, height - 3.5)
                        ctx.lineTo(width / 2, height - 6.5)
                        ctx.lineTo(1.5, height - 3.5)
                        ctx.closePath()
                        ctx.fill()
                        ctx.stroke()
                    }
                }
            }
        }

        Text {
            x: 12
            y: 2
            width: Math.max(0, parent.width - 40)
            text: uiState.minimapData.title || ""
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        Text {
            x: (uiState.minimapData.coordsX || 0) - parent.x
            y: (uiState.minimapData.coordsY || 0) - parent.y
            width: Math.max(0, uiState.minimapData.coordsWidth || 0)
            horizontalAlignment: Text.AlignRight
            text: uiState.minimapData.coordsText || ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 11
            elide: Text.ElideRight
        }

        RoChromeButton {
            x: (uiState.minimapData.closeX || 0) - parent.x
            y: (uiState.minimapData.closeY || 0) - parent.y
            width: Math.max(10, uiState.minimapData.closeWidth || 0)
            height: Math.max(10, uiState.minimapData.closeHeight || 0)
            pressed: uiState.minimapData.closePressed || false
            label: uiState.minimapData.closeLabel || ""
            labelSize: 10
        }
    }

    Item {
        x: uiState.minimapX + Math.max(0, uiState.minimapWidth - width)
        y: uiState.minimapY + uiState.minimapHeight + 6
        width: 56
        height: {
            const iconCount = (uiState.statusIcons || []).length
            return iconCount > 0 ? (iconCount * 56) + ((iconCount - 1) * 6) : 0
        }
        visible: uiState.minimapVisible && (uiState.statusIcons || []).length > 0
        z: 72

        Column {
            anchors.fill: parent
            spacing: 6

            Repeater {
                model: uiState.statusIcons || []

                delegate: Item {
                    required property var modelData
                    property real tintFraction: statusExpiryTintFraction(modelData)

                    width: 56
                    height: 56

                    Item {
                        anchors.fill: parent
                        clip: true

                        Image {
                            id: statusIconImage
                            anchors.fill: parent
                            source: statusIconSource(modelData.statusType)
                            visible: source !== "" && status === Image.Ready
                            smooth: false
                            cache: false
                        }

                        Rectangle {
                            anchors.fill: parent
                            visible: !statusIconImage.visible
                            color: "#556574"
                            radius: 8
                        }

                        Text {
                            anchors.centerIn: parent
                            visible: !statusIconImage.visible
                            text: modelData.shortName || "?"
                            color: "#f6f1e0"
                            font.family: theme.fontFamily
                            font.pixelSize: 18
                            font.bold: true
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: Math.round(parent.height * tintFraction)
                            visible: tintFraction > 0
                            color: "#c92f2f"
                            opacity: 0.2 + (0.45 * tintFraction)
                        }
                    }
                }
            }
        }
    }

    RoFrame {
        x: uiState.inventoryX
        y: uiState.inventoryY
        width: uiState.inventoryWidth
        height: uiState.inventoryHeight
        visible: false // Inventory is rendered and operated by RoCommerce.
        Text {
            x: 12
            y: 2
            text: uiState.inventoryData.title || "Inventory"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Repeater {
            model: uiState.inventoryData.systemButtons || []

            delegate: RoChromeButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.inventoryX
                y: (modelData.y || 0) - uiState.inventoryY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                label: modelData.label || ""
            }
        }

        Rectangle {
            x: 0
            y: 17
            width: parent.width
            height: parent.height - 17
            color: "transparent"
            visible: !uiState.inventoryMini

            Repeater {
                model: uiState.inventoryData.tabs || []

                delegate: Rectangle {
                    required property var modelData
                    x: (modelData.x || 0) - uiState.inventoryX
                    y: (modelData.y || 0) - uiState.inventoryY - 17
                    width: modelData.width || 0
                    height: modelData.height || 0
                    color: modelData.active ? theme.button : theme.rowAlt
                    border.width: 1
                    border.color: modelData.active ? theme.focus : theme.buttonBorder
                    visible: modelData.visible || false

                    Text {
                        anchors.centerIn: parent
                        text: modelData.label || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 9
                        font.bold: modelData.active || false
                    }
                }
            }

            Repeater {
                model: uiState.inventoryData.slots || []

                delegate: Rectangle {
                    required property var modelData
                    x: modelData.x - uiState.inventoryX
                    y: modelData.y - uiState.inventoryY - 17
                    width: modelData.width
                    height: modelData.height
                    color: modelData.hovered ? theme.rowHover : theme.fieldFill
                    border.width: 1
                    border.color: modelData.hovered ? theme.focus : theme.buttonBorder

                    Image {
                        id: inventoryIcon
                        anchors.centerIn: parent
                        width: Math.max(1, parent.width - 4)
                        height: Math.max(1, parent.height - 4)
                        fillMode: Image.PreserveAspectFit
                        smooth: false
                        cache: false
                        source: modelData.occupied && (modelData.itemId || 0) > 0 ? root.itemIconSource(modelData.itemId || 0) : ""
                        visible: source !== "" && status === Image.Ready
                    }

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 4
                        text: modelData.occupied ? modelData.label : ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 9
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        visible: modelData.occupied && !inventoryIcon.visible
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 3
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 2
                        text: (modelData.count || 0) > 1 ? modelData.count : ""
                        color: theme.titleBottom
                        font.family: theme.fontFamily
                        font.pixelSize: 9
                        font.bold: true
                    }
                }
            }

            RoScrollBar {
                x: (uiState.inventoryData.scrollTrackX || 0) - uiState.inventoryX
                y: (uiState.inventoryData.scrollTrackY || 0) - uiState.inventoryY - 17
                width: uiState.inventoryData.scrollTrackWidth || 0
                height: uiState.inventoryData.scrollTrackHeight || 0
                visible: uiState.inventoryData.scrollBarVisible || false
                thumbX: (uiState.inventoryData.scrollThumbX || 0) - (uiState.inventoryData.scrollTrackX || 0)
                thumbY: (uiState.inventoryData.scrollThumbY || 0) - (uiState.inventoryData.scrollTrackY || 0)
                thumbWidth: uiState.inventoryData.scrollThumbWidth || 0
                thumbHeight: uiState.inventoryData.scrollThumbHeight || 0
            }

            Rectangle {
                x: 0
                y: parent.height - height
                width: parent.width
                height: 21
                color: theme.rowAlt
                border.width: 1
                border.color: theme.buttonBorder

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: (uiState.inventoryData.currentItemCount || 0) + " / " + (uiState.inventoryData.maxItemCount || 0)
                    color: theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                }
            }
        }
    }

    RoFrame {
        x: uiState.storageX
        y: uiState.storageY
        width: uiState.storageWidth
        height: uiState.storageHeight
        visible: uiState.storageVisible
        Text {
            x: 12
            y: 2
            text: uiState.storageData.title || "Kafra Storage"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Repeater {
            model: uiState.storageData.systemButtons || []

            delegate: RoChromeButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.storageX
                y: (modelData.y || 0) - uiState.storageY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                label: modelData.label || ""
                labelSize: 8
                labelBold: true
            }
        }

        Rectangle {
            x: 0
            y: 17
            width: parent.width
            height: parent.height - 17
            color: "transparent"
            visible: !uiState.storageMini

            Repeater {
                model: uiState.storageData.tabs || []

                delegate: Rectangle {
                    required property var modelData
                    x: (modelData.x || 0) - uiState.storageX
                    y: (modelData.y || 0) - uiState.storageY - 17
                    width: modelData.width || 0
                    height: modelData.height || 0
                    color: modelData.active ? theme.button : theme.rowAlt
                    border.width: 1
                    border.color: modelData.active ? theme.focus : theme.buttonBorder
                    visible: modelData.visible || false

                    Text {
                        anchors.centerIn: parent
                        text: modelData.label || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 9
                        font.bold: modelData.active || false
                    }
                }
            }

            Rectangle {
                x: 36
                y: 0
                width: parent.width - 56
                height: 18
                color: theme.rowAlt
                border.width: 1
                border.color: theme.buttonBorder

                Text {
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Item"
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Qty"
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }
            }

            Repeater {
                model: uiState.storageData.slots || []

                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    x: modelData.x - uiState.storageX
                    y: modelData.y - uiState.storageY - 17
                    width: modelData.width
                    height: modelData.height
                    color: modelData.hovered ? theme.rowHover : theme.fieldFill
                    border.width: 1
                    border.color: modelData.hovered ? theme.focus : theme.buttonBorder

                    Image {
                        id: storageIcon
                        x: 5
                        y: Math.floor((parent.height - height) / 2)
                        width: 20
                        height: 20
                        fillMode: Image.PreserveAspectFit
                        smooth: false
                        cache: false
                        source: modelData.occupied && (modelData.itemId || 0) > 0 ? root.itemIconSource(modelData.itemId || 0) : ""
                        visible: source !== "" && status === Image.Ready
                    }

                    Rectangle {
                        x: 4
                        y: 3
                        width: 22
                        height: 20
                        color: theme.fieldFill
                        border.width: 1
                        border.color: theme.buttonBorder
                        visible: modelData.occupied && !storageIcon.visible
                    }

                    Text {
                        x: 30
                        width: parent.width - 88
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.occupied ? modelData.label : ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 9
                        horizontalAlignment: Text.AlignLeft
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        visible: modelData.occupied && !storageIcon.visible
                    }

                    Text {
                        x: 30
                        width: parent.width - 88
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.occupied ? modelData.label : ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 10
                        horizontalAlignment: Text.AlignLeft
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        visible: modelData.occupied && storageIcon.visible
                    }

                    Text {
                        objectName: "storageQuantity" + index
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.occupied ? Math.max(1, modelData.count || 0) : ""
                        color: theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 10
                        font.bold: true
                    }
                }
            }

            RoScrollBar {
                x: (uiState.storageData.scrollTrackX || 0) - uiState.storageX
                y: (uiState.storageData.scrollTrackY || 0) - uiState.storageY - 17
                width: uiState.storageData.scrollTrackWidth || 0
                height: uiState.storageData.scrollTrackHeight || 0
                visible: uiState.storageData.scrollBarVisible || false
                thumbX: (uiState.storageData.scrollThumbX || 0) - (uiState.storageData.scrollTrackX || 0)
                thumbY: (uiState.storageData.scrollThumbY || 0) - (uiState.storageData.scrollTrackY || 0)
                thumbWidth: uiState.storageData.scrollThumbWidth || 0
                thumbHeight: uiState.storageData.scrollThumbHeight || 0
            }

            Rectangle {
                x: 0
                y: parent.height - height
                width: parent.width
                height: 21
                color: theme.rowAlt
                border.width: 1
                border.color: theme.buttonBorder

                Text {
                    objectName: "storageCapacity"
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: (uiState.storageData.currentItemCount || 0) + " / " + (uiState.storageData.maxItemCount || 0)
                    color: theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                }
            }
        }
    }

    RoEquipment {
        x: uiState.equipX; y: uiState.equipY
        width: uiState.equipWidth; height: uiState.equipHeight
        visible: uiState.equipVisible
        mini: uiState.equipMini
        info: uiState.equipData
        previewSource: root.equipPreviewSource()
    }

    RoFrame {
        id: sourceMessengerFrame
        x: uiState.friendPartyX
        y: uiState.friendPartyY
        width: uiState.friendPartyWidth
        height: uiState.friendPartyHeight
        visible: uiState.friendPartyVisible
        z: uiState.friendPartyData.layer || 0
        Text {
            x: 12
            y: 2
            text: uiState.friendPartyData.title || "Friend / Party"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Repeater {
            model: uiState.friendPartyData.systemButtons || []

            delegate: RoChromeButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.friendPartyX
                y: (modelData.y || 0) - uiState.friendPartyY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                label: modelData.label || ""
                labelSize: 9
                labelBold: true
            }
        }

        Rectangle {
            x: 0
            y: 17
            width: parent.width
            height: parent.height - 17
            color: theme.fieldFill

            Repeater {
                model: uiState.friendPartyData.tabs || []

                delegate: Rectangle {
                    required property var modelData
                    x: (modelData.x || 0) - uiState.friendPartyX
                    y: (modelData.y || 0) - uiState.friendPartyY - 17
                    width: modelData.width || 0
                    height: modelData.height || 0
                    radius: 3
                    color: modelData.active ? theme.button : theme.rowAlt
                    border.width: 1
                    border.color: modelData.active ? theme.focus : theme.buttonBorder

                    Text {
                        anchors.centerIn: parent
                        text: modelData.label || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 10
                        font.bold: true
                    }
                }
            }

            Rectangle {
                x: 10
                y: 23
                width: parent.width - 26
                height: 18
                color: theme.rowAlt
                border.width: 1
                border.color: theme.buttonBorder

                Text {
                    x: 6
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Name"
                    color: theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }

                Text {
                    x: 110
                    anchors.verticalCenter: parent.verticalCenter
                    text: (uiState.friendPartyData.currentTab || 0) === 0 ? "State" : "Role"
                    color: theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }

                Text {
                    x: 171
                    anchors.verticalCenter: parent.verticalCenter
                    text: (uiState.friendPartyData.currentTab || 0) === 0 ? "Memo" : "Map"
                    color: theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }
            }

            Rectangle {
                x: 10
                y: 41
                width: parent.width - 26
                height: parent.height - 125
                color: theme.fieldFill
                border.width: 1
                border.color: theme.buttonBorder

                Repeater {
                    model: uiState.friendPartyData.rows || []

                    delegate: Rectangle {
                        required property var modelData
                        x: (modelData.x || 0) - uiState.friendPartyX - 10
                        y: (modelData.y || 0) - uiState.friendPartyY - 58
                        width: modelData.width || 0
                        height: modelData.height || 0
                        color: modelData.selected ? theme.rowSelected : theme.fieldFill

                        Rectangle {
                            x: 3
                            y: 3
                            width: 6
                            height: parent.height - 6
                            color: Qt.rgba(((modelData.color || 0) >> 16 & 255) / 255,
                                           ((modelData.color || 0) >> 8 & 255) / 255,
                                           ((modelData.color || 0) & 255) / 255,
                                           1.0)
                        }

                        Text {
                            x: 14
                            width: 88
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.name || ""
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }

                        Text {
                            x: 109
                            width: 50
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.status || ""
                            color: theme.muted
                            font.family: theme.fontFamily
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }

                        Text {
                            x: 171
                            width: parent.width - 175
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.detail || ""
                            color: theme.muted
                            font.family: theme.fontFamily
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                    }
                }

                RoScrollBar {
                    x: width - 12
                    y: 1
                    width: 11
                    height: parent.height - 2
                    visible: uiState.friendPartyData.scrollBarVisible || false
                    thumbX: 1
                    thumbY: (uiState.friendPartyData.scrollThumbY || 0) - (uiState.friendPartyData.scrollTrackY || 0)
                    thumbWidth: width - 2
                    thumbHeight: uiState.friendPartyData.scrollThumbHeight || 0
                }
            }

            Repeater {
                model: uiState.friendPartyData.actionButtons || []

                delegate: RoChromeButton {
                    required property var modelData
                    x: (modelData.x || 0) - uiState.friendPartyX
                    y: (modelData.y || 0) - uiState.friendPartyY - 17
                    width: modelData.width || 0
                    height: modelData.height || 0
                    visible: modelData.visible || false
                    label: modelData.label || ""
                    labelSize: 10
                    labelBold: true
                }
            }

            Rectangle {
                x: 10
                y: parent.height - 43
                width: parent.width - 20
                height: 34
                color: theme.rowAlt
                border.width: 1
                border.color: theme.buttonBorder

                Text {
                    x: 6
                    y: 4
                    text: uiState.friendPartyData.summaryTitle || ""
                    visible: (uiState.friendPartyData.currentTab || 0) !== 0
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }

                Text {
                    x: (uiState.friendPartyData.currentTab || 0) === 0 ? 112 : 86
                    width: parent.width - x - 6
                    y: (uiState.friendPartyData.currentTab || 0) === 0 ? 11 : 4
                    text: (uiState.friendPartyData.currentTab || 0) === 0 ? (uiState.friendPartyData.summaryTitle || "")+": "+(uiState.friendPartyData.summaryValue || "") : (uiState.friendPartyData.summaryValue || "")
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }

                Text {
                    x: 6
                    y: 18
                    width: parent.width - 12
                    text: uiState.friendPartyData.summarySecondaryValue || ""
                    visible: (uiState.friendPartyData.currentTab || 0) !== 0
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }
        }
    }

    Item {
        readonly property var button: uiState.friendPartyData.sourceOptions || ({})
        parent: sourceMessengerFrame
        objectName: "sourceMessengerFriendOptions"
        x: (button.x || 0)-uiState.friendPartyX; y: (button.y || 0)-uiState.friendPartyY; width: button.width || 0; height: button.height || 0
        visible: uiState.friendPartyVisible && !!button.visible
        Rectangle { anchors.fill: parent; visible: !parent.button.artwork; color: parent.button.state===2?"#b4b4b4":"#d2d2d2"; Text { text: "*"; color: "black"; font.family: "Segoe UI"; font.pixelSize: 12 } }
        Image { width: parent.button.imageWidth || 0; height: parent.button.imageHeight || 0; source: parent.button.artwork || ""; smooth: false }
    }

    RoFrame {
        x: uiState.partySetupX
        y: uiState.partySetupY
        width: uiState.partySetupWidth
        height: uiState.partySetupHeight
        visible: uiState.partySetupVisible
        Text {
            x: 12
            y: 2
            text: uiState.partySetupData.title || "Party Setup"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Repeater {
            model: uiState.partySetupData.labels || []

            delegate: Text {
                required property var modelData
                x: (modelData.x || 0) - uiState.partySetupX
                y: (modelData.y || 0) - uiState.partySetupY
                width: modelData.width || 0
                height: modelData.height || 0
                text: modelData.text || ""
                color: (modelData.header || false) ? theme.muted : theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 10
                font.bold: modelData.header || false
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }

        Repeater {
            model: uiState.partySetupData.helpIcons || []

            delegate: RoChromeButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.partySetupX
                y: (modelData.y || 0) - uiState.partySetupY
                width: modelData.width || 0
                height: modelData.height || 0
                hovered: modelData.hovered || false
                label: "?"
                labelSize: 10
                labelBold: true
            }
        }

        Rectangle {
            x: (uiState.partySetupData.nameFieldX || 0) - uiState.partySetupX
            y: (uiState.partySetupData.nameFieldY || 0) - uiState.partySetupY
            width: uiState.partySetupData.nameFieldWidth || 0
            height: uiState.partySetupData.nameFieldHeight || 0
            color: (uiState.partySetupData.showNameEdit || false) ? theme.fieldFill : "transparent"
            border.width: (uiState.partySetupData.showNameEdit || false) ? 1 : 0
            border.color: (uiState.partySetupData.nameFocused || false) ? theme.focus : theme.fieldBorder

            Text {
                x: (uiState.partySetupData.showNameEdit || false) ? 6 : 0
                width: parent.width - ((uiState.partySetupData.showNameEdit || false) ? 12 : 0)
                anchors.verticalCenter: parent.verticalCenter
                text: uiState.partySetupData.nameValue || ""
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        Repeater {
            model: uiState.partySetupData.choices || []

            delegate: Item {
                required property var modelData
                x: (modelData.x || 0) - uiState.partySetupX
                y: (modelData.y || 0) - uiState.partySetupY
                width: modelData.width || 0
                height: modelData.height || 0
                opacity: modelData.enabled === false ? 0.55 : 1.0

                Rectangle {
                    x: 0
                    y: 2
                    width: 14
                    height: 14
                    color: theme.fieldFill
                    border.width: 1
                    border.color: theme.buttonBorder

                    Rectangle {
                        x: 3
                        y: 3
                        width: 8
                        height: 8
                        color: theme.titleBottom
                        visible: modelData.selected || false
                    }
                }

                Text {
                    x: 20
                    width: parent.width - 20
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.label || ""
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }
        }

        Repeater {
            model: uiState.partySetupData.buttons || []

            delegate: RoChromeButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.partySetupX
                y: (modelData.y || 0) - uiState.partySetupY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                label: modelData.label || ""
                labelSize: 10
                labelBold: true
            }
        }

        Rectangle {
            visible: !!(uiState.partySetupData.tooltipText || "")
            x: Math.max(4, Math.min(parent.width - width - 4, ((uiState.partySetupData.tooltipX || 0) - uiState.partySetupX) - Math.floor(width / 2)))
            y: Math.max(4, Math.min(parent.height - height - 4, ((uiState.partySetupData.tooltipY || 0) - uiState.partySetupY) - height - 14))
            width: 248
            height: tooltipText.paintedHeight + 12
            color: theme.ink
            border.width: 1
            border.color: theme.buttonBorder
            z: 10

            Text {
                id: tooltipText
                x: 8
                y: 6
                width: parent.width - 16
                text: uiState.partySetupData.tooltipText || ""
                color: "#ffffff"
                font.family: theme.fontFamily
                font.pixelSize: 10
                wrapMode: Text.WordWrap
            }
        }
    }

    RoFrame {
        x: uiState.partyInviteX
        y: uiState.partyInviteY
        width: uiState.partyInviteWidth
        height: uiState.partyInviteHeight
        visible: uiState.partyInviteVisible
        Rectangle {
            x: 14
            y: 28
            width: parent.width - 28
            height: 52
            radius: 2
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder
        }

        Text {
            x: 12
            y: 2
            text: uiState.partyInviteData.title || "Party Invitation"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Text {
            x: 20
            y: 34
            width: parent.width - 40
            height: 42
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
            text: uiState.partyInviteData.bodyText || ((uiState.partyInviteData.messageLines || []).join("\n"))
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 11
        }

        Repeater {
            model: uiState.partyInviteData.buttons || []

            delegate: RoChromeButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.partyInviteX
                y: (modelData.y || 0) - uiState.partyInviteY
                width: modelData.width || 0
                height: modelData.height || 0
                label: modelData.label || ""
                labelSize: 10
                labelBold: true
            }
        }
    }

    RoSkillTree {
        x: uiState.skillListX; y: uiState.skillListY
        width: uiState.skillListWidth; height: uiState.skillListHeight
        visible: uiState.skillListVisible && !!uiState.skillListData.treeMode
        tree: uiState.skillListData
    }

    RoFrame {
        x: uiState.skillListX
        y: uiState.skillListY
        width: uiState.skillListWidth
        height: uiState.skillListHeight
        visible: uiState.skillListVisible && !uiState.skillListData.treeMode
        Text {
            x: 12
            y: 2
            text: uiState.skillListData.title || ""
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Repeater {
            model: uiState.skillListData.systemButtons || []

            delegate: RoChromeButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.skillListX
                y: (modelData.y || 0) - uiState.skillListY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                label: modelData.label || ""
            }
        }

        Rectangle {
            x: 8
            y: 20
            width: parent.width - 16
            height: parent.height - 74
            radius: theme.buttonRadius
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder
        }

        Repeater {
            model: uiState.skillListData.rows || []

            delegate: Item {
                required property var modelData
                x: modelData.x - uiState.skillListX
                y: modelData.y - uiState.skillListY
                width: modelData.width
                height: modelData.height

                Rectangle {
                    anchors.fill: parent
                    color: modelData.selected ? theme.rowSelected : (modelData.hovered ? theme.rowHover : "transparent")
                    border.width: 1
                    border.color: modelData.selected ? theme.focus : (modelData.hovered ? theme.buttonBorder : "transparent")
                }

                Rectangle {
                    width: modelData.selected ? 3 : 0
                    height: parent.height
                    color: theme.focus
                }

                Rectangle {
                    x: 4
                    y: 1
                    width: 32
                    height: 32
                    color: theme.fieldFill
                    border.width: 1
                    border.color: theme.buttonBorder

                    Image {
                        anchors.fill: parent
                        anchors.margins: 1
                        fillMode: Image.PreserveAspectFit
                        smooth: false
                        source: root.skillIconSource(modelData.skillId || 0)
                        visible: (modelData.iconVisible !== false) && source !== ""
                    }
                }

                Text {
                    x: 48
                    y: 3
                    width: parent.width - 88
                    text: modelData.name
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                Text {
                    x: 48
                    y: 18
                    width: 80
                    text: modelData.levelText
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                }

                Text {
                    x: 165
                    y: 18
                    width: parent.width - 198
                    text: modelData.rightText
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }

                RoTextButton {
                    x: modelData.upgradeX - modelData.x
                    y: modelData.upgradeY - modelData.y
                    width: modelData.upgradeWidth
                    height: modelData.upgradeHeight
                    visible: modelData.upgradeVisible
                    label: uiState.skillListData.upgradeLabel || ""
                    labelSize: 12
                    labelBold: true
                }
            }
        }

        RoScrollBar {
            x: (uiState.skillListData.scrollTrackX || 0) - uiState.skillListX
            y: (uiState.skillListData.scrollTrackY || 0) - uiState.skillListY
            width: uiState.skillListData.scrollTrackWidth || 0
            height: uiState.skillListData.scrollTrackHeight || 0
            visible: uiState.skillListData.scrollBarVisible || false
            thumbX: (uiState.skillListData.scrollThumbX || 0) - (uiState.skillListData.scrollTrackX || 0)
            thumbY: (uiState.skillListData.scrollThumbY || 0) - (uiState.skillListData.scrollTrackY || 0)
            thumbWidth: uiState.skillListData.scrollThumbWidth || 0
            thumbHeight: uiState.skillListData.scrollThumbHeight || 0
        }

        Rectangle {
            x: 8
            y: parent.height - 46
            width: parent.width - 16
            height: 38
            radius: theme.buttonRadius
            color: theme.rowAlt
            border.width: 1
            border.color: theme.buttonBorder
        }

        Text {
            x: 13
            y: parent.height - 18
            text: uiState.skillListData.skillPointText || ""
            color: theme.focus
            font.family: theme.fontFamily
            font.pixelSize: 11
            font.bold: true
        }

        Repeater {
            model: uiState.skillListData.bottomButtons || []

            delegate: RoChromeButton {
                required property var modelData
                x: modelData.x - uiState.skillListX
                y: modelData.y - uiState.skillListY
                width: modelData.width
                height: modelData.height
                pressed: modelData.pressed || false
                hovered: modelData.hovered || false
                label: modelData.label
                labelSize: 10
            }
        }
    }

    RoFrame {
        id: itemObtain
        parent: root
        objectName: "itemObtainWindow"
        property var noticeData: uiState.itemObtainData
        x: (noticeData.x || 0)*root.uiScale; y: (noticeData.y || 0)*root.uiScale
        width: noticeData.width || 180; height: 32
        scale: root.uiScale; transformOrigin: Item.TopLeft
        visible: !!noticeData.visible; z: noticeData.layer || 40
        showTitle: false
        Image {
            objectName: "itemObtainIcon"
            x: 13; y: 5; width: 24; height: 24
            source: root.itemIconSource(itemObtain.noticeData.itemId || 0, !!itemObtain.noticeData.identified)
        }
        Repeater {
            model: itemObtain.noticeData.runs || []
            Item {
                required property var modelData
                x: modelData.x; y: modelData.y
                // Rasterize at the scaled pixel size, then undo the popup's
                // transform so the glyphs are not a stretched 12px bitmap.
                Text {
                    objectName: "itemObtainTextRun"
                    text: modelData.text
                    color: modelData.color
                    textFormat: Text.PlainText
                    font.family: theme.fontFamily
                    font.pixelSize: Math.max(12, Math.round(12 * root.uiScale))
                    font.weight: Font.Medium
                    font.hintingPreference: Font.PreferNoHinting
                    renderType: Text.CurveRendering
                    scale: root.uiScale > 0 ? 1 / root.uiScale : 1
                    transformOrigin: Item.TopLeft
                }
            }
        }
    }

    component ItemDetailPanel: RoFrame {
        id: detailPanel
        property var detailData: ({})
        property int logicalX: 0
        property int logicalY: 0
        property int logicalWidth: 280
        property int logicalHeight: 120
        property bool presented: false
        property bool card: false
        readonly property string namePrefix: card ? "cardInfo" : "itemInfo"
        // Commerce is a root sibling. Keep this popup above its panels while
        // retaining the native UI coordinate scale.
        parent: root
        x: detailPanel.logicalX * root.uiScale
        y: detailPanel.logicalY * root.uiScale
        scale: root.uiScale
        transformOrigin: Item.TopLeft
        width: detailPanel.logicalWidth
        height: detailPanel.logicalHeight
        visible: detailPanel.presented
        z: detailPanel.detailData.layer || 40
        objectName: detailPanel.namePrefix+"Window"
        showTitle: false
        RoChromeButton {
            objectName: detailPanel.namePrefix+"Close"
            MouseArea { anchors.fill: parent; onClicked: uiState.commerceAction("closeItemDetail",{card:detailPanel.card}) }
            systemInk: theme.ink
            x: (root.objectOrEmpty(detailPanel.detailData.closeButton).x || 0) - detailPanel.logicalX
            y: (root.objectOrEmpty(detailPanel.detailData.closeButton).y || 0) - detailPanel.logicalY
            width: root.objectOrEmpty(detailPanel.detailData.closeButton).width || 0
            height: root.objectOrEmpty(detailPanel.detailData.closeButton).height || 0
            pressed: root.objectOrEmpty(detailPanel.detailData.closeButton).pressed || false
            hovered: root.objectOrEmpty(detailPanel.detailData.closeButton).hovered || false
            label: root.objectOrEmpty(detailPanel.detailData.closeButton).label || "X"
        }

        Rectangle {
            x: root.objectOrEmpty(detailPanel.detailData.previewRect).x || 0
            y: root.objectOrEmpty(detailPanel.detailData.previewRect).y || 0
            width: root.objectOrEmpty(detailPanel.detailData.previewRect).width || 0
            height: root.objectOrEmpty(detailPanel.detailData.previewRect).height || 0
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder

            Image {
                anchors.fill: parent
                anchors.margins: 2
                fillMode: Image.PreserveAspectFit
                smooth: false
                cache: false
                source: (detailPanel.detailData.previewUsesCollection || false)
                    ? root.collectionImageSource(detailPanel.detailData.itemId || 0, detailPanel.detailData.identified)
                    : root.itemIconSource(detailPanel.detailData.itemId || 0, detailPanel.detailData.identified)
            }

            RoChromeButton {
                x: (root.objectOrEmpty(detailPanel.detailData.graphicsButton).x || 0) - detailPanel.logicalX - parent.x
                y: (root.objectOrEmpty(detailPanel.detailData.graphicsButton).y || 0) - detailPanel.logicalY - parent.y
                width: (root.objectOrEmpty(detailPanel.detailData.graphicsButton).width || 0)
                height: (root.objectOrEmpty(detailPanel.detailData.graphicsButton).height || 0)
                visible: root.objectOrEmpty(detailPanel.detailData.graphicsButton).visible || false
                pressed: root.objectOrEmpty(detailPanel.detailData.graphicsButton).pressed || false
                hovered: root.objectOrEmpty(detailPanel.detailData.graphicsButton).hovered || false
                label: root.objectOrEmpty(detailPanel.detailData.graphicsButton).label || "View"
                labelSize: 9
            }
        }

        Text {
            objectName: detailPanel.namePrefix+"Name"
            x: root.objectOrEmpty(detailPanel.detailData.nameRect).x || 0
            y: root.objectOrEmpty(detailPanel.detailData.nameRect).y || 0
            width: root.objectOrEmpty(detailPanel.detailData.nameRect).width || 0
            height: root.objectOrEmpty(detailPanel.detailData.nameRect).height || 0
            text: detailPanel.detailData.name || ""
            color: detailPanel.detailData.identified ? theme.ink : "#808080"
            font.family: theme.fontFamily
            font.pixelSize: 12
            elide: Text.ElideRight
        }

        Flickable {
            id: itemInfoDescriptionViewport
            objectName: detailPanel.namePrefix+"DescriptionViewport"
            x: root.objectOrEmpty(detailPanel.detailData.descriptionRect).x || 0
            y: root.objectOrEmpty(detailPanel.detailData.descriptionRect).y || 0
            width: root.objectOrEmpty(detailPanel.detailData.descriptionRect).width || 0
            height: root.objectOrEmpty(detailPanel.detailData.descriptionRect).height || 0
            clip: true
            contentWidth: width
            contentHeight: itemInfoViewerColumn.height
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            property double descriptionGeneration: detailPanel.detailData.descriptionGeneration || 0
            onDescriptionGenerationChanged: contentY = 0
            Column {
                id: itemInfoViewerColumn
                width: itemInfoDescriptionViewport.width
                Repeater {
                    model: detailPanel.detailData.detailLines || []
                    Text {
                        required property var modelData
                        width: parent.width
                        text: modelData
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }
                }
                Text {
                    id: itemInfoDescription
                    objectName: detailPanel.namePrefix+"Description"
                    width: parent.width
                    text: root.roColorTextToRichText(detailPanel.detailData.description || "")
                    textFormat: Text.RichText
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignTop
                }
            }
        }

        Repeater {
            model: detailPanel.detailData.slots || []

            delegate: Rectangle {
                required property var modelData
                x: (modelData.x || 0) - detailPanel.logicalX
                y: (modelData.y || 0) - detailPanel.logicalY
                width: modelData.width || 0
                height: modelData.height || 0
                color: !(modelData.available || false)
                    ? theme.rowAlt
                    : ((modelData.occupied || false) ? theme.rowSelected : theme.fieldFill)
                border.width: 1
                border.color: (modelData.occupied || false) ? theme.focus : theme.buttonBorder

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    fillMode: Image.PreserveAspectFit
                    smooth: false
                    cache: false
                    visible: modelData.occupied || false
                    source: root.itemIconSource(modelData.itemId || 0)
                }


            }
        }
        MouseArea {
            objectName: detailPanel.namePrefix+"CardInput"
            anchors.fill: parent
            z: 2
            hoverEnabled: true
            acceptedButtons: Qt.RightButton
            onPositionChanged: function(mouse) {
                uiState.commerceAction("hoverCardSlot",{x:detailPanel.logicalX+mouse.x,y:detailPanel.logicalY+mouse.y})
            }
            onExited: uiState.commerceAction("clearCardSlotHover",{})
            onClicked: function(mouse) {
                uiState.commerceAction("describeCardSlot",{x:detailPanel.logicalX+mouse.x,y:detailPanel.logicalY+mouse.y})
            }
        }
        Rectangle {
            id: detailSlotTooltip
            objectName: detailPanel.namePrefix+"SlotTooltip"
            parent: root
            z: 5000
            visible: detailPanel.presented && !!detailPanel.detailData.slotTooltip
            scale: root.uiScale
            transformOrigin: Item.TopLeft
            width: Math.min(root.width/root.uiScale+6,detailSlotTooltipLabel.implicitWidth+12)
            height: detailSlotTooltipLabel.implicitHeight+8
            x: Math.max(-3,Math.min(root.width/root.uiScale-width+3,detailPanel.detailData.slotTooltipX || 0))*root.uiScale
            y: Math.max(-3,Math.min(root.height/root.uiScale-height+3,detailPanel.detailData.slotTooltipY || 0))*root.uiScale
            color: "#f0303030"; border.color: "#606060"; radius: 2
            Text {
                id: detailSlotTooltipLabel
                x: 6; y: 4; width: parent.width-12
                text: detailPanel.detailData.slotTooltip || ""
                color: "white"; font.family: theme.fontFamily; font.pixelSize: 12
                wrapMode: Text.Wrap
            }
        }

    }

    ItemDetailPanel {
        detailData: uiState.itemInfoData
        logicalX: uiState.itemInfoX; logicalY: uiState.itemInfoY
        logicalWidth: uiState.itemInfoWidth; logicalHeight: uiState.itemInfoHeight
        presented: uiState.itemInfoVisible
    }
    ItemDetailPanel {
        card: true
        detailData: uiState.cardInfoData
        logicalX: detailData.x || 0; logicalY: detailData.y || 0
        logicalWidth: detailData.width || 280; logicalHeight: detailData.height || 120
        presented: !!detailData.visible
    }

    RoFrame {
        x: uiState.skillDescribeX
        y: uiState.skillDescribeY
        width: uiState.skillDescribeWidth
        height: uiState.skillDescribeHeight
        visible: uiState.skillDescribeVisible
        z: 41
        Text {
            x: 12
            y: 2
            text: uiState.skillDescribeData.title || "Skill Information"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.skillDescribeData.closeButton).x || 0) - uiState.skillDescribeX
            y: (root.objectOrEmpty(uiState.skillDescribeData.closeButton).y || 0) - uiState.skillDescribeY
            width: root.objectOrEmpty(uiState.skillDescribeData.closeButton).width || 0
            height: root.objectOrEmpty(uiState.skillDescribeData.closeButton).height || 0
            pressed: root.objectOrEmpty(uiState.skillDescribeData.closeButton).pressed || false
            hovered: root.objectOrEmpty(uiState.skillDescribeData.closeButton).hovered || false
            label: root.objectOrEmpty(uiState.skillDescribeData.closeButton).label || "X"
        }

        Rectangle {
            x: 8
            y: 25
            width: 52
            height: 52
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder

            Image {
                anchors.fill: parent
                anchors.margins: 2
                fillMode: Image.PreserveAspectFit
                smooth: false
                cache: false
                source: root.skillIconSource(uiState.skillDescribeData.skillId || 0)
            }
        }

        Text {
            x: 68
            y: 25
            width: parent.width - 76
            text: uiState.skillDescribeData.name || ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 13
            font.bold: true
            elide: Text.ElideRight
        }

        Column {
            x: 68
            y: 45
            width: parent.width - 76
            spacing: 2

            Repeater {
                model: uiState.skillDescribeData.detailLines || []

                delegate: Text {
                    required property var modelData
                    width: parent.width
                    height: (modelData || "").length > 0 ? 14 : 0
                    visible: (modelData || "").length > 0
                    text: modelData
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
        }

        Rectangle {
            x: (uiState.skillDescribeData.descriptionX || 0) - uiState.skillDescribeX
            y: (uiState.skillDescribeData.descriptionY || 0) - uiState.skillDescribeY
            width: uiState.skillDescribeData.descriptionWidth || 0
            height: uiState.skillDescribeData.descriptionHeight || 0
            color: "transparent"
            clip: true

            Text {
                x: 0
                y: 8 - (uiState.skillDescribeData.descriptionScrollOffset || 0)
                width: parent.width
                height: Math.max(implicitHeight, uiState.skillDescribeData.descriptionContentHeight || 0)
                text: uiState.skillDescribeData.description || ""
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 11
                wrapMode: Text.WordWrap
                verticalAlignment: Text.AlignTop
            }
        }

        RoScrollBar {
            x: (root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).trackX || 0) - uiState.skillDescribeX
            y: (root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).trackY || 0) - uiState.skillDescribeY
            width: root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).trackWidth || 0
            height: root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).trackHeight || 0
            visible: root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).visible || false
            thumbX: (root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).thumbX || 0) - (root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).trackX || 0)
            thumbY: (root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).thumbY || 0) - (root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).trackY || 0)
            thumbWidth: root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).thumbWidth || 0
            thumbHeight: root.objectOrEmpty(uiState.skillDescribeData.descriptionScrollBar).thumbHeight || 0
        }
    }

    RoFrame {
        x: uiState.itemCollectionX
        y: uiState.itemCollectionY
        width: uiState.itemCollectionWidth
        height: uiState.itemCollectionHeight
        visible: uiState.itemCollectionVisible
        z: 42
        Text {
            x: 12
            y: 2
            text: uiState.itemCollectionData.title || "Card illustration"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.itemCollectionData.closeButton).x || 0) - uiState.itemCollectionX
            y: (root.objectOrEmpty(uiState.itemCollectionData.closeButton).y || 0) - uiState.itemCollectionY
            width: root.objectOrEmpty(uiState.itemCollectionData.closeButton).width || 0
            height: root.objectOrEmpty(uiState.itemCollectionData.closeButton).height || 0
            pressed: root.objectOrEmpty(uiState.itemCollectionData.closeButton).pressed || false
            hovered: root.objectOrEmpty(uiState.itemCollectionData.closeButton).hovered || false
            label: root.objectOrEmpty(uiState.itemCollectionData.closeButton).label || "X"
        }

        Rectangle {
            x: 8
            y: 25
            width: parent.width - 16
            height: parent.height - 33
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder

            Image {
                anchors.fill: parent
                anchors.margins: 0
                fillMode: Image.PreserveAspectFit
                smooth: false
                cache: false
                source: (uiState.itemCollectionData.mainUsesIllust || false)
                    ? root.illustImageSource(uiState.itemCollectionData.itemId || 0)
                    : ((uiState.itemCollectionData.mainUsesCollection || false)
                        ? root.collectionImageSource(uiState.itemCollectionData.itemId || 0)
                        : root.itemIconSource(uiState.itemCollectionData.itemId || 0))
            }
        }
    }

    RoFrame {
        x: uiState.itemIdentifyX
        y: uiState.itemIdentifyY
        width: uiState.itemIdentifyWidth
        height: uiState.itemIdentifyHeight
        visible: uiState.itemIdentifyVisible
        z: 43
        Text {
            x: 12
            y: 2
            text: uiState.itemIdentifyData.title || "Identify Item"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.itemIdentifyData.closeButton).x || 0) - uiState.itemIdentifyX
            y: (root.objectOrEmpty(uiState.itemIdentifyData.closeButton).y || 0) - uiState.itemIdentifyY
            width: root.objectOrEmpty(uiState.itemIdentifyData.closeButton).width || 0
            height: root.objectOrEmpty(uiState.itemIdentifyData.closeButton).height || 0
            pressed: root.objectOrEmpty(uiState.itemIdentifyData.closeButton).pressed || false
            hovered: root.objectOrEmpty(uiState.itemIdentifyData.closeButton).hovered || false
            label: root.objectOrEmpty(uiState.itemIdentifyData.closeButton).label || "X"
        }

        Rectangle {
            id: itemIdentifyList
            x: 8
            y: 27
            width: Math.max(0, parent.width - 30)
            height: 128
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder
            clip: true

            Text {
                anchors.centerIn: parent
                visible: (uiState.itemIdentifyData.rows || []).length === 0
                text: uiState.itemIdentifyData.emptyText || "No unidentified items available."
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 10
            }

            Repeater {
                model: uiState.itemIdentifyData.rows || []

                delegate: Rectangle {
                    required property var modelData
                    x: (modelData.x || 0) - uiState.itemIdentifyX - itemIdentifyList.x
                    y: (modelData.y || 0) - uiState.itemIdentifyY - itemIdentifyList.y
                    width: modelData.width || 0
                    height: modelData.height || 0
                    color: (modelData.selected || false) ? theme.rowSelected : ((modelData.hovered || false) ? theme.rowHover : theme.fieldFill)
                    border.width: 1
                    border.color: (modelData.selected || false) ? theme.focus : theme.buttonBorder

                    Rectangle {
                        x: 4
                        y: 4
                        width: 24
                        height: 24
                        color: theme.fieldFill
                        border.width: 1
                        border.color: theme.buttonBorder

                        Image {
                            anchors.fill: parent
                            anchors.margins: 1
                            fillMode: Image.PreserveAspectFit
                            smooth: false
                            cache: false
                            source: root.itemIconSource(modelData.itemId || 0, modelData.identified)
                        }
                    }

                    Text {
                        objectName: "itemIdentifyItemLabel"
                        x: 34
                        y: 5
                        width: parent.width - 70
                        text: modelData.label || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        font.bold: modelData.selected || false
                        elide: Text.ElideRight
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        y: 5
                        visible: (modelData.count || 0) > 1
                        text: modelData.count || 0
                        color: theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 10
                    }
                }
            }
        }

        RoScrollBar {
            x: (root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).trackX || 0) - uiState.itemIdentifyX
            y: (root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).trackY || 0) - uiState.itemIdentifyY
            width: root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).trackWidth || 0
            height: root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).trackHeight || 0
            visible: root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).visible || false
            thumbX: (root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).thumbX || 0) - (root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).trackX || 0)
            thumbY: (root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).thumbY || 0) - (root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).trackY || 0)
            thumbWidth: root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).thumbWidth || 0
            thumbHeight: root.objectOrEmpty(uiState.itemIdentifyData.scrollBar).thumbHeight || 0
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.itemIdentifyData.okButton).x || 0) - uiState.itemIdentifyX
            y: (root.objectOrEmpty(uiState.itemIdentifyData.okButton).y || 0) - uiState.itemIdentifyY
            width: root.objectOrEmpty(uiState.itemIdentifyData.okButton).width || 0
            height: root.objectOrEmpty(uiState.itemIdentifyData.okButton).height || 0
            enabled: root.objectOrEmpty(uiState.itemIdentifyData.okButton).enabled || false
            pressed: root.objectOrEmpty(uiState.itemIdentifyData.okButton).pressed || false
            hovered: root.objectOrEmpty(uiState.itemIdentifyData.okButton).hovered || false
            label: root.objectOrEmpty(uiState.itemIdentifyData.okButton).label || "OK"
            labelSize: 10
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.itemIdentifyData.cancelButton).x || 0) - uiState.itemIdentifyX
            y: (root.objectOrEmpty(uiState.itemIdentifyData.cancelButton).y || 0) - uiState.itemIdentifyY
            width: root.objectOrEmpty(uiState.itemIdentifyData.cancelButton).width || 0
            height: root.objectOrEmpty(uiState.itemIdentifyData.cancelButton).height || 0
            pressed: root.objectOrEmpty(uiState.itemIdentifyData.cancelButton).pressed || false
            hovered: root.objectOrEmpty(uiState.itemIdentifyData.cancelButton).hovered || false
            label: root.objectOrEmpty(uiState.itemIdentifyData.cancelButton).label || "Cancel"
            labelSize: 10
        }
    }

    RoFrame {
        objectName: "skillChoiceWindow"
        x: uiState.skillSelectX
        y: uiState.skillSelectY
        width: uiState.skillSelectWidth
        height: uiState.skillSelectHeight
        visible: uiState.skillSelectVisible
        z: 44
        Text {
            x: 12
            y: 2
            text: uiState.skillSelectData.title || "Select"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.skillSelectData.closeButton).x || 0) - uiState.skillSelectX
            y: (root.objectOrEmpty(uiState.skillSelectData.closeButton).y || 0) - uiState.skillSelectY
            width: root.objectOrEmpty(uiState.skillSelectData.closeButton).width || 0
            height: root.objectOrEmpty(uiState.skillSelectData.closeButton).height || 0
            pressed: root.objectOrEmpty(uiState.skillSelectData.closeButton).pressed || false
            hovered: root.objectOrEmpty(uiState.skillSelectData.closeButton).hovered || false
            label: root.objectOrEmpty(uiState.skillSelectData.closeButton).label || "X"
        }

        Text {
            objectName: "skillChoiceRecipe"
            x: 8
            y: 27
            width: parent.width - 16
            height: uiState.skillSelectData.recipeHeight || 0
            visible: height > 0
            clip: true
            text: uiState.skillSelectData.recipeDescription || ""
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 12
        }

        Rectangle {
            id: skillSelectList
            visible: !uiState.skillSelectData.productionConfirmation
            x: 8
            y: 27 + (uiState.skillSelectData.recipeHeight || 0)
            width: Math.max(0, parent.width - 30)
            height: 128
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder
            clip: true

            Text {
                anchors.centerIn: parent
                visible: (uiState.skillSelectData.rows || []).length === 0
                text: uiState.skillSelectData.emptyText || "Nothing to select."
                width: parent.width - 16
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 10
            }

            Repeater {
                model: uiState.skillSelectData.rows || []

                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    objectName: "skillChoiceRow" + index
                    x: (modelData.x || 0) - uiState.skillSelectX - skillSelectList.x
                    y: (modelData.y || 0) - uiState.skillSelectY - skillSelectList.y
                    width: modelData.width || 0
                    height: modelData.height || 0
                    color: (modelData.selected || false) ? theme.rowSelected : ((modelData.hovered || false) ? theme.rowHover : theme.fieldFill)
                    border.width: 1
                    border.color: (modelData.selected || false) ? theme.focus : theme.buttonBorder

                    Rectangle {
                        x: 4
                        y: 4
                        width: 24
                        height: 24
                        visible: modelData.showIcon || false
                        color: theme.fieldFill
                        border.width: 1
                        border.color: theme.buttonBorder

                        Image {
                            anchors.fill: parent
                            anchors.margins: 1
                            fillMode: Image.PreserveAspectFit
                            smooth: false
                            cache: false
                            source: root.itemIconSource(modelData.itemId || 0, modelData.identified)
                        }
                    }

                    Text {
                        objectName: "skillChoiceLabel"
                        x: (modelData.showIcon || false) ? 34 : 8
                        y: 5
                        width: parent.width - ((modelData.showIcon || false) ? 70 : 44)
                        text: modelData.label || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        font.bold: modelData.selected || false
                        elide: Text.ElideRight
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        y: 5
                        visible: (modelData.count || 0) > 1
                        text: modelData.count || 0
                        color: theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 10
                    }
                }
            }
        }

        Repeater {
            model: uiState.skillSelectData.materialSlots || []
            delegate: Rectangle {
                required property var modelData
                required property int index
                objectName: "skillChoiceMaterial" + index
                x: modelData.x - uiState.skillSelectX
                y: modelData.y - uiState.skillSelectY
                width: modelData.width
                height: modelData.height
                color: theme.fieldFill
                border.color: theme.buttonBorder

                Image {
                    id: materialIcon
                    anchors.fill: parent
                    anchors.margins: 4
                    fillMode: Image.PreserveAspectFit
                    smooth: false
                    cache: false
                    source: modelData.itemId ? root.itemIconSource(modelData.itemId, true) : ""
                }
                Text {
                    anchors.centerIn: parent
                    visible: modelData.itemId > 0 && materialIcon.status !== Image.Ready
                    text: modelData.itemId || ""
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 12
                }
            }
        }

        RoScrollBar {
            x: (root.objectOrEmpty(uiState.skillSelectData.scrollBar).trackX || 0) - uiState.skillSelectX
            y: (root.objectOrEmpty(uiState.skillSelectData.scrollBar).trackY || 0) - uiState.skillSelectY
            width: root.objectOrEmpty(uiState.skillSelectData.scrollBar).trackWidth || 0
            height: root.objectOrEmpty(uiState.skillSelectData.scrollBar).trackHeight || 0
            visible: root.objectOrEmpty(uiState.skillSelectData.scrollBar).visible || false
            thumbX: (root.objectOrEmpty(uiState.skillSelectData.scrollBar).thumbX || 0) - (root.objectOrEmpty(uiState.skillSelectData.scrollBar).trackX || 0)
            thumbY: (root.objectOrEmpty(uiState.skillSelectData.scrollBar).thumbY || 0) - (root.objectOrEmpty(uiState.skillSelectData.scrollBar).trackY || 0)
            thumbWidth: root.objectOrEmpty(uiState.skillSelectData.scrollBar).thumbWidth || 0
            thumbHeight: root.objectOrEmpty(uiState.skillSelectData.scrollBar).thumbHeight || 0
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.skillSelectData.okButton).x || 0) - uiState.skillSelectX
            y: (root.objectOrEmpty(uiState.skillSelectData.okButton).y || 0) - uiState.skillSelectY
            width: root.objectOrEmpty(uiState.skillSelectData.okButton).width || 0
            height: root.objectOrEmpty(uiState.skillSelectData.okButton).height || 0
            enabled: root.objectOrEmpty(uiState.skillSelectData.okButton).enabled || false
            pressed: root.objectOrEmpty(uiState.skillSelectData.okButton).pressed || false
            hovered: root.objectOrEmpty(uiState.skillSelectData.okButton).hovered || false
            label: root.objectOrEmpty(uiState.skillSelectData.okButton).label || "OK"
            labelSize: 10
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.skillSelectData.cancelButton).x || 0) - uiState.skillSelectX
            y: (root.objectOrEmpty(uiState.skillSelectData.cancelButton).y || 0) - uiState.skillSelectY
            width: root.objectOrEmpty(uiState.skillSelectData.cancelButton).width || 0
            height: root.objectOrEmpty(uiState.skillSelectData.cancelButton).height || 0
            pressed: root.objectOrEmpty(uiState.skillSelectData.cancelButton).pressed || false
            hovered: root.objectOrEmpty(uiState.skillSelectData.cancelButton).hovered || false
            label: root.objectOrEmpty(uiState.skillSelectData.cancelButton).label || "Cancel"
            labelSize: 10
        }
    }

    RoFrame {
        objectName: "itemCompositionWindow"
        x: uiState.itemCompositionX
        y: uiState.itemCompositionY
        width: uiState.itemCompositionWidth
        height: uiState.itemCompositionHeight
        visible: uiState.itemCompositionVisible
        z: 43
        Text {
            x: 12
            y: 2
            text: uiState.itemCompositionData.title || "Compound Item"
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.itemCompositionData.closeButton).x || 0) - uiState.itemCompositionX
            y: (root.objectOrEmpty(uiState.itemCompositionData.closeButton).y || 0) - uiState.itemCompositionY
            width: root.objectOrEmpty(uiState.itemCompositionData.closeButton).width || 0
            height: root.objectOrEmpty(uiState.itemCompositionData.closeButton).height || 0
            pressed: root.objectOrEmpty(uiState.itemCompositionData.closeButton).pressed || false
            hovered: root.objectOrEmpty(uiState.itemCompositionData.closeButton).hovered || false
            label: root.objectOrEmpty(uiState.itemCompositionData.closeButton).label || "X"
        }

        Rectangle {
            id: itemCompositionList
            x: 8
            y: 27
            width: Math.max(0, parent.width - 30)
            height: 128
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder
            clip: true

            Text {
                anchors.centerIn: parent
                visible: (uiState.itemCompositionData.rows || []).length === 0
                text: uiState.itemCompositionData.emptyText || "No equipment can accept this card."
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 10
            }

            Repeater {
                model: uiState.itemCompositionData.rows || []

                delegate: Rectangle {
                    required property var modelData
                    objectName: "itemCompositionRow" + modelData.itemIndex
                    x: (modelData.x || 0) - uiState.itemCompositionX - itemCompositionList.x
                    y: (modelData.y || 0) - uiState.itemCompositionY - itemCompositionList.y
                    width: modelData.width || 0
                    height: modelData.height || 0
                    color: (modelData.selected || false) ? theme.rowSelected : ((modelData.hovered || false) ? theme.rowHover : theme.fieldFill)
                    border.width: 1
                    border.color: (modelData.selected || false) ? theme.focus : theme.buttonBorder

                    Rectangle {
                        x: 4
                        y: 4
                        width: 24
                        height: 24
                        color: theme.fieldFill
                        border.width: 1
                        border.color: theme.buttonBorder

                        Image {
                            anchors.fill: parent
                            anchors.margins: 1
                            fillMode: Image.PreserveAspectFit
                            smooth: false
                            cache: false
                            source: root.itemIconSource(modelData.itemId || 0, modelData.identified)
                        }
                    }

                    Text {
                        objectName: "itemCompositionItemLabel"
                        x: 34
                        y: 5
                        width: parent.width - 70
                        text: modelData.label || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        font.bold: modelData.selected || false
                        elide: Text.ElideRight
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        y: 5
                        visible: (modelData.count || 0) > 1
                        text: modelData.count || 0
                        color: theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 10
                    }
                }
            }
        }

        RoScrollBar {
            x: (root.objectOrEmpty(uiState.itemCompositionData.scrollBar).trackX || 0) - uiState.itemCompositionX
            y: (root.objectOrEmpty(uiState.itemCompositionData.scrollBar).trackY || 0) - uiState.itemCompositionY
            width: root.objectOrEmpty(uiState.itemCompositionData.scrollBar).trackWidth || 0
            height: root.objectOrEmpty(uiState.itemCompositionData.scrollBar).trackHeight || 0
            visible: root.objectOrEmpty(uiState.itemCompositionData.scrollBar).visible || false
            thumbX: (root.objectOrEmpty(uiState.itemCompositionData.scrollBar).thumbX || 0) - (root.objectOrEmpty(uiState.itemCompositionData.scrollBar).trackX || 0)
            thumbY: (root.objectOrEmpty(uiState.itemCompositionData.scrollBar).thumbY || 0) - (root.objectOrEmpty(uiState.itemCompositionData.scrollBar).trackY || 0)
            thumbWidth: root.objectOrEmpty(uiState.itemCompositionData.scrollBar).thumbWidth || 0
            thumbHeight: root.objectOrEmpty(uiState.itemCompositionData.scrollBar).thumbHeight || 0
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.itemCompositionData.okButton).x || 0) - uiState.itemCompositionX
            y: (root.objectOrEmpty(uiState.itemCompositionData.okButton).y || 0) - uiState.itemCompositionY
            width: root.objectOrEmpty(uiState.itemCompositionData.okButton).width || 0
            height: root.objectOrEmpty(uiState.itemCompositionData.okButton).height || 0
            enabled: root.objectOrEmpty(uiState.itemCompositionData.okButton).enabled || false
            pressed: root.objectOrEmpty(uiState.itemCompositionData.okButton).pressed || false
            hovered: root.objectOrEmpty(uiState.itemCompositionData.okButton).hovered || false
            label: root.objectOrEmpty(uiState.itemCompositionData.okButton).label || "OK"
            labelSize: 10
        }

        RoChromeButton {
            x: (root.objectOrEmpty(uiState.itemCompositionData.cancelButton).x || 0) - uiState.itemCompositionX
            y: (root.objectOrEmpty(uiState.itemCompositionData.cancelButton).y || 0) - uiState.itemCompositionY
            width: root.objectOrEmpty(uiState.itemCompositionData.cancelButton).width || 0
            height: root.objectOrEmpty(uiState.itemCompositionData.cancelButton).height || 0
            pressed: root.objectOrEmpty(uiState.itemCompositionData.cancelButton).pressed || false
            hovered: root.objectOrEmpty(uiState.itemCompositionData.cancelButton).hovered || false
            label: root.objectOrEmpty(uiState.itemCompositionData.cancelButton).label || "Cancel"
            labelSize: 10
        }
    }

    RoFrame {
        x: uiState.optionX
        y: uiState.optionY
        width: uiState.optionWidth
        height: uiState.optionHeight
        visible: uiState.optionVisible
        z: 90
        Text {
            x: 12
            y: 2
            text: uiState.optionData.title || ""
            color: theme.titleText
            font.family: theme.fontFamily
            font.pixelSize: theme.titleSize
            font.weight: Font.DemiBold
        }

        Repeater {
            model: uiState.optionData.systemButtons || []

            delegate: RoChromeButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.optionX
                y: (modelData.y || 0) - uiState.optionY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                label: modelData.label || ""
                labelSize: 8
            }
        }

        Rectangle {
            x: (uiState.optionData.contentX || 0) - uiState.optionX
            y: (uiState.optionData.contentY || 0) - uiState.optionY
            width: uiState.optionData.contentWidth || 0
            height: uiState.optionData.contentHeight || 0
            color: theme.fieldFill
            border.width: 1
            border.color: theme.buttonBorder
            visible: !(uiState.optionData.collapsed || false)
        }

        Repeater {
            model: uiState.optionData.tabs || []

            delegate: RoTabButton {
                required property var modelData
                x: modelData.x - uiState.optionX
                y: modelData.y - uiState.optionY
                width: modelData.width
                height: modelData.height
                visible: !(uiState.optionData.collapsed || false)
                selected: modelData.active
                label: modelData.label
            }
        }

        Repeater {
            model: uiState.optionData.toggles || []

            delegate: Item {
                required property var modelData
                x: modelData.x - uiState.optionX
                y: modelData.y - uiState.optionY
                width: (uiState.optionData.contentWidth || 0) - 24
                height: Math.max(modelData.height, 16)
                visible: !(uiState.optionData.collapsed || false)

                Rectangle {
                    id: optionToggleBox
                    x: 0
                    y: 0
                    width: modelData.width
                    height: modelData.height
                    color: modelData.checked ? theme.rowSelected : theme.fieldFill
                    border.width: 1
                    border.color: theme.buttonBorder
                }

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: modelData.width + 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.label
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                }

                Text {
                    anchors.centerIn: optionToggleBox
                    text: modelData.checked ? "X" : ""
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }
            }
        }

        Repeater {
            model: uiState.optionData.sliders || []

            delegate: Item {
                required property var modelData
                x: modelData.x - uiState.optionX
                y: modelData.y - uiState.optionY
                width: modelData.width
                height: modelData.height
                visible: !(uiState.optionData.collapsed || false)
                readonly property int sliderMin: modelData.minValue !== undefined ? modelData.minValue : 0
                readonly property int sliderMax: modelData.maxValue !== undefined ? Math.max(sliderMin + 1, modelData.maxValue) : 127
                readonly property real sliderRange: Math.max(1, sliderMax - sliderMin)

                Text {
                    x: -60
                    y: -1
                    width: 56
                    text: modelData.label
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    horizontalAlignment: Text.AlignRight
                }

                Rectangle {
                    x: 0
                    y: 4
                    width: parent.width
                    height: Math.max(1, parent.height - 8)
                    color: theme.scrollTrack
                    border.width: 1
                    border.color: theme.buttonBorder
                }

                Rectangle {
                    x: 4 + ((Math.max(0, parent.width - 8) * ((modelData.value || 0) - parent.sliderMin)) / parent.sliderRange) - 4
                    y: -2
                    width: 8
                    height: parent.height + 4
                    radius: 4
                    color: theme.button
                    border.width: 1
                    border.color: theme.focus
                }

                Text {
                    x: parent.width + 8
                    y: -1
                    width: 42
                    text: modelData.valueText || ""
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                }
            }
        }

        Repeater {
            model: uiState.optionData.graphicsRows || []

            delegate: Rectangle {
                required property var modelData
                x: modelData.x - uiState.optionX
                y: modelData.y - uiState.optionY
                width: modelData.width
                height: modelData.height
                radius: theme.buttonRadius
                visible: !(uiState.optionData.collapsed || false)
                color: theme.fieldFill
                border.width: 1
                border.color: theme.buttonBorder

                Text {
                    x: 8
                    y: 4
                    text: modelData.label
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                }

                Text {
                    x: 110
                    y: 4
                    width: Math.max(0, parent.width - 170)
                    text: modelData.value
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                RoChromeButton {
                    x: modelData.prevX - modelData.x
                    y: modelData.prevY - modelData.y
                    width: modelData.prevWidth
                    height: modelData.prevHeight
                    label: modelData.prevLabel || ""
                    labelSize: 10
                    labelBold: true
                }

                RoChromeButton {
                    x: modelData.nextX - modelData.x
                    y: modelData.nextY - modelData.y
                    width: modelData.nextWidth
                    height: modelData.nextHeight
                    label: modelData.nextLabel || ""
                    labelSize: 10
                    labelBold: true
                }
            }
        }

        Item {
            id: keybindingPanel
            x: (uiState.optionData.contentX || 0) - uiState.optionX
            y: (uiState.optionData.contentY || 0) - uiState.optionY
            width: uiState.optionData.contentWidth || 0
            height: uiState.optionData.contentHeight || 0
            visible: !(uiState.optionData.collapsed || false) && uiState.optionData.activeTab === 3

            Text {
                x: 12; y: 10
                text: "Shortcut keys"
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 15
                font.bold: true
            }
            Text {
                x: 12; y: 29
                text: "Choose a bar, then select a key to change."
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 10
            }
            Rectangle {
                x: 12; y: 45
                width: parent.width - 24; height: 32
                radius: 6
                color: theme.rowAlt
            }
            Repeater {
                model: 3
                delegate: Rectangle {
                    required property int index
                    x: 12 + index * Math.floor((keybindingPanel.width - 24) / 3)
                    y: 45
                    width: Math.floor((keybindingPanel.width - 24) / 3)
                    height: 32
                    radius: 6
                    color: uiState.optionData.keybindingBar === index ? theme.titleBottom : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "Bar " + (index + 1)
                        color: uiState.optionData.keybindingBar === index ? theme.titleText : theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        font.bold: true
                    }
                }
            }
            Text {
                x: 12; y: 263
                width: parent.width - 24
                text: "Changes save automatically.\nPress Esc to cancel an assignment."
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 10
                lineHeight: 1.3
            }
        }

        Repeater {
            model: uiState.optionData.keybindings || []

            delegate: Item {
                required property var modelData
                x: modelData.x - uiState.optionX
                y: modelData.y - uiState.optionY
                width: modelData.width
                height: modelData.height
                visible: !(uiState.optionData.collapsed || false) && uiState.optionData.activeTab === 3

                Text {
                    z: 1
                    x: 9; y: 6
                    text: "SLOT " + (modelData.column + 1)
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 8
                    opacity: 0.55
                }

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: modelData.capturing ? theme.rowSelected : theme.fieldFill
                    border.width: 1
                    border.color: modelData.capturing ? theme.focus : theme.buttonBorder

                    Text {
                        x: 9; y: 21
                        width: parent.width - 18
                        text: modelData.capturing ? "Press a key…" : (modelData.value || "")
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        font.bold: true
                        horizontalAlignment: Text.AlignLeft
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                }
            }
        }

        RoChromeButton {
            id: optionRestartButton
            readonly property var restartButtonData: uiState.optionData.restartButton || ({})
            x: (restartButtonData.x || 0) - uiState.optionX
            y: (restartButtonData.y || 0) - uiState.optionY
            width: restartButtonData.width || 0
            height: restartButtonData.height || 0
            visible: restartButtonData.visible || false
            label: optionRestartButton.restartButtonData.label || ""
            labelSize: 10
        }

        RoChromeButton {
            id: optionApplyButton
            readonly property var applyButtonData: uiState.optionData.applyButton || ({})
            x: (applyButtonData.x || 0) - uiState.optionX
            y: (applyButtonData.y || 0) - uiState.optionY
            width: applyButtonData.width || 0
            height: applyButtonData.height || 0
            visible: applyButtonData.visible || false
            label: optionApplyButton.applyButtonData.label || ""
            labelSize: 10
        }
    }

    RoFrame {
        showTitle: false
        x: uiState.shopChoiceX
        y: uiState.shopChoiceY
        width: uiState.shopChoiceWidth
        height: uiState.shopChoiceHeight
        visible: uiState.shopChoiceVisible
        Text {
            x: 12
            y: 10
            text: uiState.shopChoiceTitle
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 15
            font.bold: true
        }

        Text {
            x: 14
            y: 28
            width: parent.width - 28
            text: uiState.shopChoicePrompt
            color: theme.muted
            font.family: theme.fontFamily
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
        }

        Repeater {
            model: uiState.shopChoiceButtons

            delegate: RoTextButton {
                required property var modelData
                x: modelData.x - uiState.shopChoiceX
                y: modelData.y - uiState.shopChoiceY
                width: modelData.width
                height: modelData.height
                pressed: modelData.pressed || false
                hovered: modelData.hot || false
                label: modelData.label
                labelSize: 12
                labelBold: false
            }
        }
    }

    RoFrame {
        showTitle: false
        x: uiState.serverPanelX
        y: uiState.serverPanelY
        width: uiState.serverPanelWidth
        height: uiState.serverPanelHeight
        visible: uiState.serverSelectVisible
        Column {
            anchors.fill: parent
            anchors.margins: 10
            spacing: uiState.serverPanelData.characterServers ? 2 : 4

            Text {
                text: uiState.serverPanelData.title || ""
                height: uiState.serverPanelData.characterServers ? 18 : implicitHeight
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 14
                font.bold: true
            }

            Repeater {
                model: uiState.serverEntryLabels.length

                delegate: Rectangle {
                    readonly property bool isSelected: index === uiState.serverSelectedIndex
                    readonly property bool isHovered: index === uiState.serverHoverIndex
                    readonly property int statusWidth: uiState.serverPanelData.characterServers ? 88 : 64
                    readonly property int labelLeft: isSelected ? 14 : 8
                    readonly property string labelText: {
                        var base = String(uiState.serverEntryLabels[index] || "")
                        if (base.length === 0) {
                            base = "Server " + (index + 1)
                        }
                        return uiState.serverPanelData.characterServers ? base : "#" + (index + 1) + " " + base
                    }
                    readonly property string detailText: {
                        if (isSelected && !uiState.serverPanelData.characterServers) {
                            return "Selected"
                        }
                        var value = String(uiState.serverEntryDetails[index] || "")
                        if (value.length > 0) {
                            return value
                        }
                        return ""
                    }

                    width: parent ? parent.width : 0
                    height: uiState.serverPanelData.characterServers ? 22 : 24
                    radius: 2
                    color: isSelected
                        ? theme.rowSelected
                        : (isHovered ? theme.rowHover : theme.fieldFill)
                    border.width: 1
                    border.color: isSelected ? theme.focus : theme.buttonBorder
                    clip: true

                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: isSelected ? 3 : 0
                        color: theme.focus
                        visible: isSelected
                    }

                    Text {
                        id: serverLabel
                        x: labelLeft
                        width: Math.max(1, parent.width - labelLeft - statusWidth - 12)
                        anchors.verticalCenter: parent.verticalCenter
                        text: labelText
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 12
                        font.bold: isSelected
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        z: 1
                    }

                    Text {
                        id: serverStatus
                        x: parent.width - statusWidth - 8
                        width: statusWidth
                        anchors.verticalCenter: parent.verticalCenter
                        text: detailText
                        color: isSelected ? theme.ink : theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 12
                        font.bold: isSelected
                        textFormat: Text.PlainText
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        z: 1
                    }
                }
            }
        }
    }

    RoLogin {
        x: uiState.loginPanelX
        y: uiState.loginPanelY
        width: uiState.loginPanelWidth
        height: uiState.loginPanelHeight
        visible: uiState.loginPanelVisible
        info: uiState.loginPanelLabels
        buttons: uiState.loginButtons
        accountId: uiState.loginUserId
        passwordMask: uiState.loginPasswordMask
        passwordFocused: uiState.loginPasswordFocused
        rememberAccount: uiState.loginSaveAccountChecked
        caretVisible: root.loginCaretVisible
    }

    Rectangle {
        x: uiState.charSelectPanelX
        y: uiState.charSelectPanelY
        width: uiState.charSelectPanelWidth
        height: uiState.charSelectPanelHeight
        color: "transparent"
        border.width: 0
        visible: uiState.charSelectVisible

        Image {
            anchors.fill: parent
            fillMode: Image.Stretch
            smooth: false
            cache: false
            source: parent.visible ? ("image://openmidgard/charselectpanel?rev=" + root.charSelectPanelKey()) : ""
        }

        Repeater {
            model: uiState.charSelectSlots

            delegate: Item {
                required property var modelData
                x: modelData.x - uiState.charSelectPanelX
                y: modelData.y - uiState.charSelectPanelY
                width: modelData.width
                height: modelData.height

                Image {
                    x: 0
                    y: 0
                    width: implicitWidth
                    height: implicitHeight
                    fillMode: Image.Pad
                    smooth: false
                    cache: false
                    visible: modelData.selected
                    source: visible ? "image://openmidgard/charselectslotselected" : ""
                }
            }
        }

        Repeater {
            model: uiState.charSelectSelectedDetails.fields || []

            delegate: Text {
                required property var modelData
                x: (modelData.x || 0) - uiState.charSelectPanelX
                y: (modelData.y || 0) - uiState.charSelectPanelY
                width: modelData.width || 0
                height: modelData.height || 0
                text: modelData.text || ""
                color: "#4b4b4b"
                font.family: theme.fontFamily
                font.pixelSize: 11
            }
        }

        Repeater {
            model: uiState.charSelectPageButtons

            delegate: Rectangle {
                required property var modelData
                x: (modelData.x || 0) - uiState.charSelectPanelX
                y: (modelData.y || 0) - uiState.charSelectPanelY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                color: "transparent"
                border.width: 0

                Image {
                    anchors.fill: parent
                    fillMode: Image.Pad
                    smooth: false
                    cache: false
                    visible: (modelData.label || "") === ""
                    source: visible
                        ? ("image://openmidgard/charselectpage/" + ((modelData.id || 0) < 0 ? "prev" : "next"))
                        : ""
                }

                Text {
                    anchors.centerIn: parent
                    visible: (modelData.label || "") !== ""
                    text: modelData.label || ""
                    color: "#5a5448"
                    font.family: theme.fontFamily
                    font.pixelSize: 18
                    font.bold: true
                }
            }
        }

        Repeater {
            model: uiState.charSelectActionButtons

            delegate: RoTextButton {
                required property var modelData
                x: (modelData.x || 0) - uiState.charSelectPanelX
                y: (modelData.y || 0) - uiState.charSelectPanelY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                label: modelData.label || ""
                labelSize: 11
                labelBold: true
            }
        }
    }

    Rectangle {
        x: uiState.makeCharPanelX
        y: uiState.makeCharPanelY
        width: uiState.makeCharPanelWidth
        height: uiState.makeCharPanelHeight
        color: "transparent"
        border.width: 0
        visible: uiState.makeCharVisible

        Image {
            anchors.fill: parent
            fillMode: Image.Stretch
            smooth: false
            cache: false
            source: parent.visible
                ? ("image://openmidgard/makecharpanel?rev="
                    + ((uiState.makeCharPanelData && uiState.makeCharPanelData.imageRevision) || 0)
                    + "&buttons=" + root.makeCharPanelButtonsKey())
                : ""
        }

        RoField {
            x: 62
            y: 244
            width: 100
            height: 18
            editing: uiState.makeCharNameFocused
        }

        Text {
            x: 68
            y: 246
            width: 88
            text: uiState.makeCharName + (uiState.makeCharNameFocused && root.loginCaretVisible ? "|" : "")
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 12
            elide: Text.ElideRight
        }

        Repeater {
            model: uiState.makeCharStatFields

            delegate: Text {
                required property var modelData
                x: (modelData.x || 0) - uiState.makeCharPanelX
                y: (modelData.y || 0) - uiState.makeCharPanelY
                width: 30
                text: modelData.value !== undefined ? modelData.value : ""
                color: "#3c2414"
                font.family: theme.fontFamily
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
            }
        }

        Repeater {
            model: uiState.makeCharButtons

            delegate: Item {
                required property var modelData
                x: (modelData.x || 0) - uiState.makeCharPanelX
                y: (modelData.y || 0) - uiState.makeCharPanelY
                width: modelData.width || 0
                height: modelData.height || 0
            }
        }
    }

    }

    Item {
        id: cutinWindow
        objectName: "cutinWindow"
        z: 10000
        visible: uiState.cutinType >= 0 && cutinImage.status === Image.Ready
        width: cutinImage.implicitWidth
        height: cutinImage.implicitHeight + (uiState.cutinType === 3 ? 24 : 0)
        x: uiState.cutinType === 0 ? 200 - width / 2
            : (uiState.cutinType === 2 ? root.width - 200 - width / 2 : (root.width - width) / 2)
        y: uiState.cutinType <= 2 ? root.height - height : (root.height - height) / 2

        Rectangle {
            visible: uiState.cutinType === 3
            width: parent.width
            height: 24
            color: theme.titleBottom
            border.color: theme.buttonBorder
            MouseArea {
                property bool cutinPointerInput: true
                anchors.fill: parent
                drag.target: cutinWindow
                drag.axis: Drag.XAndYAxis
            }
        }

        Image {
            id: cutinImage
            x: 0
            y: uiState.cutinType === 3 ? 24 : 0
            width: implicitWidth
            height: implicitHeight
            source: uiState.cutinType >= 0
                ? ("image://openmidgard/cutin?rev=" + uiState.cutinRevision)
                : ""
            fillMode: Image.Stretch
            asynchronous: false
        }

        MouseArea {
            property bool cutinPointerInput: true
            visible: uiState.cutinType === 4
            anchors.fill: cutinImage
            drag.target: cutinWindow
            drag.axis: Drag.XAndYAxis
        }

        Rectangle {
            objectName: "cutinCloseButton"
            visible: uiState.cutinType === 3 || uiState.cutinType === 4
            x: parent.width - 21
            y: 3
            width: 18
            height: 18
            radius: 2
            color: closeCutinMouse.containsMouse ? theme.buttonHover : theme.button
            border.color: theme.buttonBorder
            Text {
                anchors.centerIn: parent
                text: "×"
                color: theme.ink
                font.pixelSize: 15
            }
            MouseArea {
                id: closeCutinMouse
                property bool cutinPointerInput: true
                anchors.fill: parent
                hoverEnabled: true
                onClicked: uiState.closeCutinRequested()
            }
        }
    }
    Repeater {
        model: (uiState.chatWindowUi || {}).histories || []
        delegate: Rectangle {
            required property var modelData
            objectName: "detachedChatHistory" + modelData.kind
            parent: uiLayer
            x: modelData.x; y: modelData.y
            width: modelData.width; height: modelData.height
            visible: modelData.visible
            z: modelData.layer || 0
            color: "#2a2723"; border.color: "#80745e"
            Rectangle { width: parent.width; height: 16; color: "#505a64" }
            Text { objectName: "detachedSourceLabel" + modelData.kind; x: 5; width: Math.max(0,parent.width-70); height: 16; clip: true; text: modelData.label === undefined ? (modelData.kind === 0 ? "ST" : "BT") : modelData.label; color: "white"; font.pixelSize: 12 }
            Text { x: parent.width - 18; height: 16; text: "x"; color: "white"; font.pixelSize: 12 }
            Text { x: parent.width - 65; height: 16; visible: modelData.kind === 1; text: "Attach"; color: "white"; font.pixelSize: 12 }
            Text {
                readonly property var bounds: parent.modelData.battleOption || ({})
                objectName: "detachedBattleOptionsButton" + parent.modelData.kind
                x: bounds.x || 0; y: bounds.y || 0; width: bounds.width || 0; height: bounds.height || 0
                visible: parent.modelData.kind === 1
                text: "B"; color: "white"; font.pixelSize: 12
            }
            Item {
                id: detachedViewport
                readonly property var history: parent.modelData
                readonly property var bounds: history.history || ({})
                objectName: "detachedChatViewport" + history.kind
                x: bounds.x || 0; y: bounds.y || 0
                width: bounds.width || 0; height: bounds.height || 0
                clip: true
                Repeater {
                    model: detachedViewport.history.rows || []
                    delegate: Text {
                        required property var modelData
                        required property int index
                        objectName: "detachedChatRow" + detachedViewport.history.kind + "_" + index
                        x: 2; y: index * 14 + 3
                        width: detachedViewport.width - (detachedViewport.history.scrollVisible ? 16 : 3)
                        height: 18
                        text: modelData.text; color: modelData.color
                        font.family: "Noto Sans"; font.pixelSize: 12; font.contextFontMerging: true
                        textFormat: Text.PlainText; wrapMode: Text.NoWrap; clip: true
                    }
                }
            }
            RoSourceScrollBar {
                trackBounds: detachedViewport.history.scrollTrack || ({})
                thumbBounds: detachedViewport.history.scrollThumb || ({})
                upBounds: detachedViewport.history.scrollUp || ({})
                downBounds: detachedViewport.history.scrollDown || ({})
                arrowPrefix: "detachedScrollArrow"+detachedViewport.history.kind+"_"
                shown: detachedViewport.history.scrollVisible || false
            }
        }
    }
    Rectangle {
        readonly property var mini: (uiState.chatWindowUi || {}).mini || ({})
        objectName: "detachedChatMini"
        parent: uiLayer
        x: mini.x || 0; y: mini.y || 0; width: 64; height: 32
        visible: mini.visible || false; z: mini.layer || 0
        color: "#373c41"
        Rectangle { width: 32; height: 32; color: parent.mini.st ? "#5a789b" : "#373c41" }
        Rectangle { x: 32; width: 32; height: 32; color: parent.mini.bt ? "#5a789b" : "#373c41" }
        Text { objectName: "chatMiniStLabel"; x: 4; width: 28; height: 32; clip: true; verticalAlignment: Text.AlignVCenter; text: parent.mini.stLabel === undefined ? "ST" : parent.mini.stLabel; color: "white"; font.pixelSize: 12 }
        Text { objectName: "chatMiniBtLabel"; x: 36; width: 28; height: 32; clip: true; verticalAlignment: Text.AlignVCenter; text: parent.mini.btLabel === undefined ? "BT" : parent.mini.btLabel; color: "white"; font.pixelSize: 12 }
    }

    Rectangle {
        id: battleOptionsWindow
        parent: uiLayer
        readonly property var optionData: (uiState.chatWindowUi || {}).battleOptions || ({})
        objectName: "chatBattleOptionsWindow"
        x: optionData.x || 0; y: optionData.y || 0; width: optionData.width || 0; height: optionData.height || 0
        visible: optionData.visible || false; z: optionData.layer || 0
        color: "#dcdcdc"; clip: true
        Rectangle { width: parent.width; height: 17; color: "#505a64" }
        Text { x: 17; y: 2; text: battleOptionsWindow.optionData.title || ""; color: "white"; font.family: "Noto Sans"; font.pixelSize: 12 }
        Text { x: 3; y: 2; text: "-"; color: "white"; font.pixelSize: 12 }
        Text { x: parent.width-14; y: 2; text: "x"; color: "white"; font.pixelSize: 12 }
        Repeater {
            model: battleOptionsWindow.optionData.rows || []
            delegate: Item {
                required property var modelData
                required property int index
                x: 25; y: 19+index*20; width: battleOptionsWindow.width-40; height: 20
                objectName: "battleOptionRow"+modelData.index
                Rectangle { anchors.fill: parent; color: "white"; visible: parent.modelData.selected }
                Rectangle {
                    x: 2; y: 3; width: 11; height: 11; color: "white"
                    Rectangle { x: 2; y: 2; width: 7; height: 7; color: "#23642d"; visible: parent.parent.modelData.enabled }
                }
                Text { x: 25; y: 3; text: parent.modelData.text; color: "black"; font.family: "Noto Sans"; font.pixelSize: 12 }
            }
        }
        RoSourceScrollBar {
            trackBounds: battleOptionsWindow.optionData.scrollTrack || ({})
            thumbBounds: battleOptionsWindow.optionData.scrollThumb || ({})
            upBounds: battleOptionsWindow.optionData.scrollUp || ({})
            downBounds: battleOptionsWindow.optionData.scrollDown || ({})
            arrowPrefix: "battleScrollArrow"
            shown: true
        }
    }

    RoChatRoomSettings { parent: uiLayer; settings: (uiState.chatWindowUi || {}).roomSettings || []; message: (uiState.chatWindowUi || {}).roomMessage || ({}); menu: (uiState.chatWindowUi || {}).roomMenu || ({}) }
    RoPetInfo { parent: uiLayer; petData: (uiState.chatWindowUi || {}).petInfo || ({}) }
    RoInstance { parent: uiLayer; dungeon: (uiState.chatWindowUi || {}).instance || ({}) }
    RoQuestJournal { parent: uiLayer; journal: (uiState.chatWindowUi || {}).questJournal || ({}) }
    Repeater {
        parent: uiLayer
        model: (uiState.chatWindowUi || {}).companionStatus || []
        delegate: RoCompanionStatus { required property var modelData; status: modelData }
    }
    Repeater {
        parent: uiLayer
        model: (uiState.chatWindowUi || {}).companionSkillLists || []
        delegate: RoCompanionSkillList { required property var modelData; list: modelData }
    }
    RoPetEggList { parent: root; uiScale: root.uiScale; eggData: (uiState.chatWindowUi || {}).petEgg || ({}) }
    RoPetTaming { parent: root; uiScale: root.uiScale; tamingData: (uiState.chatWindowUi || {}).petTaming || ({}) }
    RoChatRoomEntries { parent: uiLayer; titleItems: (uiState.chatWindowUi || {}).roomTitles || []; passwordData: (uiState.chatWindowUi || {}).roomPassword || ({}) }
    RoChatRoom { parent: uiLayer; roomData: (uiState.chatWindowUi || {}).room || ({}) }
    RoWhisperWindows { parent: uiLayer; windows: (uiState.chatWindowUi || {}).whisperWindows || [] }
    RoAutoMessage { parent: uiLayer; editorData: (uiState.chatWindowUi || {}).autoMessage || ({}) }
    RoTipOfTheDay { parent: uiLayer; tipData: (uiState.chatWindowUi || {}).tip || ({}) }
    RoCommandList { parent: uiLayer; commandData: (uiState.chatWindowUi || {}).commandList || ({}) }
    RoSourceHelpBalloon { parent: uiLayer; helpData: (uiState.chatWindowUi || {}).sourceHelp || ({}) }
    RoSourceHelpBalloon {
        parent: uiLayer
        objectName: "sourceBroadcastNotice"
        helpData: (uiState.chatWindowUi || {}).sourceBroadcast || ({})
    }
    RoFriendOptions { parent: uiLayer; optionData: (uiState.chatWindowUi || {}).friendOptions || ({}) }

}
