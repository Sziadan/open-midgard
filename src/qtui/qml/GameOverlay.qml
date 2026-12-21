import QtQuick 2.15
import QtQml.Models 2.15

Item {
    id: root
    RoTheme { id: theme }
    property Item selectedTranscript: null
    readonly property string selectedChatText: selectedTranscript ? selectedTranscript.selection : ""
    function clearChatSelection() {
        if (selectedTranscript) selectedTranscript.resetSelection()
        selectedTranscript = null
    }
    function beginChatSelection(kind, sx, sy) {
        clearChatSelection()
        let panel = kind === -1 ? mainChatContent : null
        for (let i = 0; !panel && i < histories.count; ++i) {
            const item = histories.itemAt(i)
            if (item && item.modelData.kind === kind) panel = item
        }
        if (panel && panel.transcriptItem.beginSelection(sx, sy))
            selectedTranscript = panel.transcriptItem
        return !!selectedTranscript
    }
    function extendChatSelection(sx, sy) {
        if (selectedTranscript) selectedTranscript.extendSelection(sx, sy)
    }

    readonly property var windowLayers: (uiState.chatWindowUi || {}).windowLayers || ({})
    RoAuction { parent: uiLayer; auction: uiState.auctionData || ({}) }
    RoProhibitionHistory { parent: uiLayer; history: uiState.prohibitionData || ({}) }
    Repeater {
        parent: uiLayer
        id: groundPromptSlots
        // A list model reset recreates the title canvas on every edit.
        readonly property var prompts: uiState.groundPrompts || []
        model: prompts.length
        RoGroundPrompt {
            required property int index
            prompt: groundPromptSlots.prompts[index] || ({})
        }
    }
    RoGuild { parent: uiLayer; z: root.windowLayers.guild || 0 }
    RoCommerce { uiScale: root.uiScale; windowLayer: uiLayer; windowLayers: root.windowLayers }
    // A child's z cannot escape its parent. Share the root with commerce
    // and item details, converting native logical coordinates exactly once.
    component GameplayPopup: RoFrame {
        parent: uiLayer
        required property int logicalX
        required property int logicalY
        x: logicalX
        y: logicalY
    }
    width: parent ? parent.width : 1280
    height: parent ? parent.height : 720
    property real uiScale: Math.max(0.5, uiState.uiScale || 1.0)

    function objectOrEmpty(value) {
        return value || ({})
    }

    function rgbaColor(red, green, blue, alpha) {
        return Qt.rgba(red / 255.0, green / 255.0, blue / 255.0, Math.max(0.0, Math.min(1.0, alpha)))
    }

    function chatTabLabel(label) {
        return label === "ST" ? "Chat" : label === "BT" ? "Battle" : label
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

        let out = "<span style=\"color:" + theme.ink + "\">"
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
            + "&quality=" + (uiState.equipData.spriteQuality || 0)
    }

    Image {
        anchors.fill: parent
        // Fit illustrated menu and loading backgrounds without distorting
        // their proportions or snapping enlarged pixels to the screen grid.
        visible: source !== ""
        fillMode: Image.PreserveAspectCrop
        clip: true
        smooth: true
        cache: false
        source: (uiState.loginPanelVisible
            || uiState.serverSelectVisible
            || uiState.charSelectVisible
            || uiState.makeCharVisible
            || uiState.loadingVisible)
            ? "image://openmidgard/wallpaper?rev=" + encodeURIComponent(uiState.wallpaperRevision || "none")
            : ""
    }

    // Keep a single painted crest outside the changing nameplate delegates.
    // Moving the target only translates the cached canvas.
    Item {
        id: targetCrest
        objectName: "attackTargetMarker"
        readonly property var point: uiState.targetMarker
        visible: !!point
        enabled: false
        width: 40; height: 26
        x: point ? root.clampOverlayX(point.x - width / 2, width) : 0
        y: point ? root.clampOverlayY(point.y - height - 4 - lift, height) : 0
        z: 1999

        // Match the native arrow's four-pixel sway without animating the actor
        // anchor or restarting the cycle when a moving target changes position.
        property real lift: 0
        SequentialAnimation on lift {
            running: targetCrest.visible
            loops: Animation.Infinite
            NumberAnimation { from: 0; to: 4; duration: 700; easing.type: Easing.InOutSine }
            NumberAnimation { from: 4; to: 0; duration: 700; easing.type: Easing.InOutSine }
        }

        Canvas {
            width: parent.width * 2; height: parent.height * 2
            scale: 0.5
            transformOrigin: Item.TopLeft
            onPaint: {
                const c = getContext("2d")
                c.save()
                c.clearRect(0, 0, width, height)
                c.scale(2, 2)
                c.translate(20, 0)
                c.lineJoin = "round"
                c.strokeStyle = "#18284b"
                c.lineWidth = 1.5

                // Mirrored ivory feathers with a blue underside.
                for (const side of [-1, 1]) {
                    c.save()
                    c.scale(side, 1)
                    c.beginPath()
                    c.moveTo(4, 8)
                    c.quadraticCurveTo(12, 8, 18.5, 3.5)
                    c.quadraticCurveTo(18, 8, 14, 10)
                    c.lineTo(16.5, 9.5)
                    c.quadraticCurveTo(14, 15, 5, 16)
                    c.closePath()
                    c.fillStyle = "#a0c9ef"
                    c.fill()
                    c.stroke()
                    c.beginPath()
                    c.moveTo(6, 8.5)
                    c.quadraticCurveTo(12, 8.5, 17.5, 5)
                    c.quadraticCurveTo(14, 10, 6, 11)
                    c.fillStyle = "#fffdf2"
                    c.fill()
                    c.restore()
                }

                // The long lower facet points to the actor's center line.
                function facet(color, points) {
                    c.beginPath()
                    c.moveTo(points[0], points[1])
                    for (let i = 2; i < points.length; i += 2)
                        c.lineTo(points[i], points[i + 1])
                    c.closePath()
                    c.fillStyle = color
                    c.fill()
                }
                facet("#ffe19b", [0,1.5, 9,9, 0,24.5, -9,9])
                c.stroke()
                facet("#9a193e", [0,4, 6.5,9.5, 0,21, -6.5,9.5])
                facet("#e33950", [-6.5,9.5, 0,4, 2,10, 0,21])
                facet("#ff7863", [0,4, 6.5,9.5, 2,10])
                facet("#ffb391", [-6.5,9.5, 0,4, 2,10])
                facet("#fff9df", [-4.5,9, 0,5, -1.5,9])
                c.restore()
            }
        }
    }

    // Numeric Repeater count changes rebuild every existing label. Append
    // and remove only the tail, keeping up to eight slots for the next hover.
    // Build the first two reusable slots with the overlay, before the
    // first hover or target lock. Both remain hidden until populated.
    ListModel {
        id: labelSlots
        ListElement { slot: 0 }
        ListElement { slot: 1 }
    }
    Repeater {
        id: worldLabels
        readonly property var entries: uiState.anchorPositions
        readonly property var styles: uiState.anchorStyles
        readonly property int entryCount: entries.length
        readonly property var blank: ({text: "", background: "transparent", foreground: "transparent"})
        function syncSlots() {
            if (labelSlots.count > Math.max(8, entryCount))
                labelSlots.remove(Math.max(8, entryCount), labelSlots.count - Math.max(8, entryCount))
            while (labelSlots.count < entryCount)
                labelSlots.append({slot: labelSlots.count})
        }
        onEntryCountChanged: syncSlots()
        Component.onCompleted: syncSlots()
        model: labelSlots

        delegate: Item {
            required property int index
            id: labelSlot
            readonly property bool inUse: index < worldLabels.entryCount
            visible: inUse
            readonly property var positionData: inUse ? (worldLabels.entries[index] || worldLabels.blank) : worldLabels.blank
            readonly property var modelData: inUse ? (worldLabels.styles[index] || worldLabels.blank) : worldLabels.blank
            property bool isPartyHpBar: modelData.kind === "partyHpBar"
            property bool isUiTooltip: modelData.kind === "uiTooltip"
            // Reapplying font.bold on coordinate changes can override RoLabel's
            // initial font weight and shift the centered text.
            readonly property bool labelBold: modelData.bold !== false
            property bool hasEmblem: !!modelData.emblemSource
            property bool hasGuild: !!modelData.guildText
            property int nameplateTextHeight: Math.max(1, Math.ceil(label.implicitHeight)) + (hasGuild ? 2 + Math.ceil(guildLabel.implicitHeight) : 0)
            property int emblemExtent: hasEmblem && hasGuild ? nameplateTextHeight : 0
            property int emblemSlot: emblemExtent > 0 ? emblemExtent + 6 : 0
            property int bubblePaddingX: modelData.showBubble === false ? 0 : (modelData.paddingX || 12)
            property int bubblePaddingY: modelData.showBubble === false ? 0 : (modelData.paddingY || 8)
            property int maxTextWidth: wrapText
                ? Math.max(1, Math.min(modelData.maxTextWidth || root.width, root.width - bubblePaddingX - 16))
                : (modelData.maxTextWidth || 0)
            property bool wrapText: isUiTooltip || modelData.wrap === true
            property int textWidth: {
                const measured = Math.max(1, Math.ceil(isUiTooltip ? tooltipMetrics.advanceWidth : Math.max(label.implicitWidth || 1, hasGuild ? guildRow.width : 0) + emblemSlot))
                return maxTextWidth > 0 ? Math.min(maxTextWidth, measured) : measured
            }
            property int anchorX: modelData.centered === true
                ? Math.round((positionData.x || 0) - width / 2)
                : (positionData.x || 0)
            property int anchorY: modelData.bottomAligned === true
                ? Math.round((positionData.y || 0) - height)
                : (positionData.y || 0)
            x: root.clampOverlayX(anchorX, width)
            y: root.clampOverlayY(anchorY, height)
            z: isPartyHpBar ? -1 : (modelData.z || 2000)
            width: isPartyHpBar ? (modelData.width || 60) : (textWidth + bubblePaddingX)
            height: isPartyHpBar ? (modelData.height || 5) : (nameplateTextHeight + bubblePaddingY)

            TextMetrics {
                id: tooltipMetrics
                text: isUiTooltip ? (modelData.text || "") : ""
                font: label.font
            }

            Loader {
                active: parent.isPartyHpBar
                anchors.fill: parent
                sourceComponent: Rectangle {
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
                objectName: labelSlot.inUse ? "hoverGuildEmblem" : ""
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

                RoLabel {
                    id: guildLabel
                    textFormat: Text.PlainText
                    objectName: labelSlot.inUse ? "hoverGuildName" : ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.guildText || ""
                    color: modelData.foreground
                    font: label.font
                    horizontalAlignment: Text.AlignHCenter
                }
            }

            RoLabel {
                id: label
                objectName: labelSlot.inUse ? "hoverPlayerName" : ""
                x: Math.floor(parent.bubblePaddingX / 2) + parent.emblemSlot
                y: Math.floor(parent.bubblePaddingY / 2)
                width: parent.textWidth - parent.emblemSlot
                text: modelData.text
                visible: !parent.isPartyHpBar
                color: modelData.foreground
                font.family: theme.fontFamily
                font.pixelSize: modelData.fontPixelSize || (parent.isUiTooltip ? theme.fontSize : 14)
                font.bold: parent.labelBold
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

    RoRowRepeater {
        id: notificationRows
        sourceRows: uiState.notifications || []

        delegate: Rectangle {
            id: badge
            required property int rowIndex
            readonly property var modelData: notificationRows.rows[rowIndex] ?? ({})
            readonly property bool job: !!modelData.job
            x: modelData.x
            y: modelData.y
            width: modelData.width
            height: modelData.height
            z: 2100
            radius: 12
            border.color: "#ffe196"
            gradient: Gradient {
                GradientStop { position: 0; color: badge.job ? "#7050ab" : "#3168a8" }
                GradientStop { position: 1; color: badge.job ? "#352760" : "#162f60" }
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 2
                radius: 10
                color: "transparent"
                border.color: "#47ffffff"
            }
            // Draw the emblems at double resolution for 100–200% UI scaling.
            Canvas {
                readonly property bool skillBadge: badge.job
                onSkillBadgeChanged: requestPaint()
                x: 4; y: 3; width: 72; height: 72
                scale: 0.5
                transformOrigin: Item.TopLeft
                onPaint: {
                    const c = getContext("2d")
                    c.reset()
                    c.scale(2, 2)
                    function polygon(color, points) {
                        c.fillStyle = color
                        c.beginPath()
                        c.moveTo(points[0], points[1])
                        for (let i = 2; i < points.length; i += 2)
                            c.lineTo(points[i], points[i+1])
                        c.closePath()
                        c.fill()
                    }
                    c.fillStyle = "#4807193a"
                    c.beginPath()
                    c.arc(18,18,16,0,Math.PI*2)
                    c.fill()
                    if (badge.job) {
                        // Open spellbook with a four-point star.
                        polygon("#dcad60", [5,14,18,18,31,14,31,27,22,28,18,31,14,28,5,27])
                        polygon("#fffaea", [6,12,13,13,17,16,17,28,13,25,6,24])
                        polygon("#d7ceff", [30,12,23,13,19,16,19,28,23,25,30,24])
                        polygon("#ffe28d", [18,3,20,8,25,9,20,11,18,16,16,11,11,9,16,8])
                    } else {
                        // Winged rank insignia.
                        for (let side = 0; side < 2; ++side) {
                            c.save()
                            if (side) { c.translate(36,0); c.scale(-1,1) }
                            polygon("#f4fcff", [1,11,12,14,15,20,7,18])
                            polygon("#96d9ff", [6,19,14,21,16,26,10,24])
                            c.restore()
                        }
                        polygon("#ffd06d", [18,4,27,15,21,13,21,26,18,31,15,26,15,13,9,15])
                        polygon("#fff7ce", [18,5,18,27,16,25,16,12,11,14])
                    }
                }
            }
            Text {
                x: 41; y: 5
                text: badge.job ? "JOB UP" : "BASE UP"
                font { family: theme.fontFamily; pixelSize: 10; bold: true; letterSpacing: 0.6 }
                color: "#ffe39b"
            }
            Text {
                x: 41; y: 17
                text: badge.job ? "Skills" : "Status"
                font { family: theme.fontFamily; pixelSize: 14; bold: true }
                color: "white"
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
                id: npcChoices
                readonly property var entries: uiState.npcMenuOptions || []
                model: entries.length

                delegate: RoMenuRow {
                    required property int index
                    readonly property var modelData: npcChoices.entries[index] ?? ""
                    width: parent.width
                    height: 18
                    selected: index === uiState.npcMenuSelectedIndex
                    hovered: index === uiState.npcMenuHoverIndex
                    label: modelData
                    labelFormat: Text.RichText
                }
            }
        }

        Repeater {
            id: npcMenuActions
            readonly property var entries: uiState.npcMenuButtons || []
            model: entries.length

            delegate: RoTextButton {
                required property int index
                readonly property var modelData: npcMenuActions.entries[index] || ({})
                x: (modelData.x || 0) - uiState.npcMenuX
                y: (modelData.y || 0) - uiState.npcMenuY
                width: modelData.width || 0
                height: modelData.height || 0
                pressed: modelData.pressed || false
                label: modelData.label || ""
            }
        }
    }

    RoFrame {
        id: sayDialog
        z: root.windowLayers.dialog || 0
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
        RoLabel {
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

    GameplayPopup {
        z: 5000
        showTitle: false
        logicalX: uiState.npcInputX
        logicalY: uiState.npcInputY
        width: uiState.npcInputWidth
        height: uiState.npcInputHeight
        visible: uiState.npcInputVisible
        RoLabel {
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

            Item {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                clip: true

                RoLabel {
                    id: npcInputValue
                    objectName: "npcInputValue"
                    x: Math.min(0, parent.width - width - 2)
                    anchors.verticalCenter: parent.verticalCenter
                    text: uiState.npcInputText || ""
                    font.pixelSize: 12
                }
                RoLabel {
                    x: 3
                    width: parent.width - x
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !npcInputValue.text.length
                    text: uiState.npcInputPlaceholder || ""
                    color: theme.muted
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
                RoCaret {
                    objectName: "npcInputCaret"
                    x: npcInputValue.x + npcInputValue.width + 1
                    anchors.verticalCenter: parent.verticalCenter
                    value: npcInputValue.text
                    height: 15
                }
            }
        }

        Repeater {
            id: npcInputActions
            readonly property var entries: uiState.npcInputButtons || []
            model: entries.length

            delegate: RoTextButton {
                required property int index
                readonly property var modelData: npcInputActions.entries[index] || ({})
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
        z: root.windowLayers.chooser || 0
        showTitle: false
        x: uiState.chooseMenuX
        y: uiState.chooseMenuY
        width: uiState.chooseMenuWidth
        height: uiState.chooseMenuHeight
        visible: uiState.chooseMenuVisible
        Repeater {
            id: disconnectChoices
            readonly property var entries: uiState.chooseMenuOptions || []
            model: entries.length

            delegate: Rectangle {
                required property int index
                readonly property var modelData: disconnectChoices.entries[index] ?? ({})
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

                RoLabel {
                    anchors.centerIn: parent
                    text: modelData
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 12
                }
            }
        }
    }

    GameplayPopup {
        titleLabel: itemShopCaptionLabel
        logicalX: uiState.itemShopX
        logicalY: uiState.itemShopY
        width: uiState.itemShopWidth
        height: uiState.itemShopHeight
        visible: uiState.itemShopVisible
        objectName: "itemShopWindow"
        z: uiState.itemShopData.layer || 0
        RoWindowTitle {
            id: itemShopCaptionLabel
            text: uiState.itemShopData.title || uiState.itemShopTitle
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

                    RoLabel {
                        x: 26
                        y: 2
                        width: (uiState.itemShopData.showQuantity || false) ? 160 : (parent.width - 110)
                        text: uiState.itemShopData.nameLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                    }

                    RoLabel {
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

                    RoLabel {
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

                RoRowRepeater {
                    id: itemShopRowsRepeater
                    sourceRows: uiState.itemShopRows || []

                    delegate: Rectangle {
                        required property int rowIndex
                        required property int index
                        readonly property var modelData: itemShopRowsRepeater.rows[rowIndex] || ({})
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
                            smooth: uiState.smoothSprites
                            cache: false
                            source: (modelData.itemId || 0) > 0
                                ? root.itemIconSource(modelData.itemId || 0, modelData.identified)
                                : ""
                            visible: source !== ""
                        }

                        RoLabel {
                            x: 24
                            y: 2
                            width: (uiState.itemShopData.showQuantity || false) ? 160 : (parent.width - 110)
                            text: modelData.name
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        RoLabel {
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

                        RoLabel {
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

    GameplayPopup {
        titleLabel: itemPurchaseCaptionLabel
        logicalX: uiState.itemPurchaseX
        logicalY: uiState.itemPurchaseY
        width: uiState.itemPurchaseWidth
        height: uiState.itemPurchaseHeight
        visible: uiState.itemPurchaseVisible
        objectName: "itemPurchaseWindow"
        z: uiState.itemPurchaseData.layer || 0
        RoWindowTitle {
            id: itemPurchaseCaptionLabel
            text: uiState.itemPurchaseData.title || ""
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

                    RoLabel {
                        x: 4
                        y: 2
                        text: uiState.itemPurchaseData.nameLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                    }

                    RoLabel {
                        x: 78
                        y: 2
                        width: 32
                        text: uiState.itemPurchaseData.quantityLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                    }

                    RoLabel {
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

                RoRowRepeater {
                    id: itemPurchaseRowsRepeater
                    sourceRows: uiState.itemPurchaseRows || []

                    delegate: Rectangle {
                        required property int rowIndex
                        required property int index
                        readonly property var modelData: itemPurchaseRowsRepeater.rows[rowIndex] || ({})
                        objectName: "npcShopBuyDealRow_" + index
                        width: parent.width
                        height: 18
                        color: modelData.selected ? theme.rowSelected : (modelData.hover ? theme.rowHover : "transparent")

                        Rectangle {
                            width: modelData.selected ? 3 : 0
                            height: parent.height
                            color: theme.focus
                        }

                        RoLabel {
                            x: 4
                            y: 2
                            width: 70
                            text: modelData.name
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        RoLabel {
                            x: 78
                            y: 2
                            width: 32
                            text: modelData.quantity
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignHCenter
                        }

                        RoLabel {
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

        RoLabel {
            x: 10
            y: uiState.itemPurchaseData.totalTop || parent.height - 75
            text: uiState.itemPurchaseData.totalLabel || ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 11
        }

        RoLabel {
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

        RoLabel {
            x: 10
            y: uiState.itemPurchaseData.balanceTop || 0
            text: uiState.itemPurchaseData.balanceLabel || ""
            visible: text.length > 0
            color: theme.titleBottom
            font.family: theme.fontFamily
            font.pixelSize: 11
        }

        Repeater {
            id: purchaseActions
            readonly property var entries: uiState.itemPurchaseButtons || []
            model: entries.length

            delegate: RoTextButton {
                required property int index
                readonly property var modelData: purchaseActions.entries[index] || ({})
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

    GameplayPopup {
        titleLabel: itemSellCaptionLabel
        logicalX: uiState.itemSellX
        logicalY: uiState.itemSellY
        width: uiState.itemSellWidth
        height: uiState.itemSellHeight
        visible: uiState.itemSellVisible
        objectName: "itemSellWindow"
        z: uiState.itemSellData.layer || 0
        RoWindowTitle {
            id: itemSellCaptionLabel
            text: uiState.itemSellData.title || ""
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

                    RoLabel {
                        x: 4
                        y: 2
                        text: uiState.itemSellData.nameLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                    }

                    RoLabel {
                        x: 78
                        y: 2
                        width: 32
                        text: uiState.itemSellData.quantityLabel || ""
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                    }

                    RoLabel {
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

                RoRowRepeater {
                    id: itemSellRowsRepeater
                    sourceRows: uiState.itemSellRows || []

                    delegate: Rectangle {
                        required property int rowIndex
                        required property int index
                        readonly property var modelData: itemSellRowsRepeater.rows[rowIndex] || ({})
                        objectName: "npcShopSellDealRow_" + index
                        width: parent.width
                        height: 18
                        color: modelData.selected ? theme.rowSelected : (modelData.hover ? theme.rowHover : "transparent")

                        Rectangle {
                            width: modelData.selected ? 3 : 0
                            height: parent.height
                            color: theme.focus
                        }

                        RoLabel {
                            x: 4
                            y: 2
                            width: 70
                            text: modelData.name
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        RoLabel {
                            x: 78
                            y: 2
                            width: 32
                            text: modelData.quantity
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignHCenter
                        }

                        RoLabel {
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

        RoLabel {
            x: 10
            y: parent.height - 75
            objectName: "npcShopSellTotalLabel"
            text: uiState.itemSellData.totalLabel || ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 11
        }

        RoLabel {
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
            id: sellActions
            readonly property var entries: uiState.itemSellButtons || []
            model: entries.length

            delegate: RoTextButton {
                required property int index
                readonly property var modelData: sellActions.entries[index] || ({})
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
        z: root.windowLayers.shortcuts || 0
        visible: uiState.shortCutVisible
        clip: true
        Repeater {
            // Retain the three rows of nine controls across loading screens.
            // Data is cleared immediately when the session hides the bar.
            id: shortcutCells
            readonly property var entries: uiState.shortCutSlots
            model: Math.max(27, entries.length)

            delegate: Rectangle {
                required property int index
                readonly property var slotData: shortcutCells.entries[index] || ({})
                visible: index < shortcutCells.entries.length
                x: 5 + (slotData.column || 0) * 29
                y: 4 + (slotData.row || 0) * 29
                width: 24
                height: 24
                color: slotData.hover ? theme.rowHover : theme.fieldFill
                border.width: 1
                border.color: slotData.hover ? theme.focus : (slotData.isSkill ? theme.titleBottom : theme.buttonBorder)
                radius: theme.buttonRadius

                Image {
                    id: shortCutIcon
                    anchors.fill: parent
                    anchors.margins: 1
                    fillMode: Image.PreserveAspectFit
                    smooth: !slotData.isSkill && uiState.smoothSprites
                    source: slotData.isSkill
                        ? root.skillIconSource(slotData.skillId || 0)
                        : root.itemIconSource(slotData.itemId || 0)
                    visible: !!slotData.occupied && source !== ""
                }

                RoLabel {
                    anchors.centerIn: parent
                    width: parent.width - 4
                    text: slotData.occupied ? (slotData.isSkill ? "S" : "I") : ""
                    visible: !shortCutIcon.visible
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }

                RoLabel {
                    anchors.right: parent.right
                    anchors.rightMargin: 2
                    anchors.bottom: parent.bottom
                    text: slotData.count > 0 ? slotData.count : ""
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
            RoButtonIcon { symbol: "+"; ink: theme.ink }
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
            RoButtonIcon { symbol: "−"; ink: theme.ink }
        }
    }

    RoBasicInfo {
        x: uiState.basicInfoX
        y: uiState.basicInfoY
        width: uiState.basicInfoWidth
        height: uiState.basicInfoHeight
        z: root.windowLayers.basic || 0
        visible: uiState.basicInfoVisible
        mini: uiState.basicInfoMini
        info: uiState.basicInfoData
    }

    RoStatus {
        x: uiState.statusX; y: uiState.statusY
        width: uiState.statusWidth; height: uiState.statusHeight
        z: root.windowLayers.status || 0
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
        readonly property int headerHeight: (chatUi.sourceRects || {}).header?.height || 0
        readonly property color historyColor: "#233454"
        readonly property int chatFontSize: chatUi.fontPixelSize || 13
        opacity: root.chatChromeOpacity(chatUi)
        Behavior on opacity {
            NumberAnimation {
                duration: 160
                easing.type: Easing.InOutQuad
            }
        }
        Item {
            width: parent.width; height: chatWindowChrome.headerHeight
            visible: chatWindowChrome.chatUi.expanded !== false
            clip: true
            Rectangle {
                x: 1; width: parent.width - 2; height: parent.height + radius
                radius: theme.radius
                gradient: Gradient {
                    GradientStop { position: 0; color: theme.titleTop }
                    GradientStop { position: 1; color: theme.titleBottom }
                }
            }
            Repeater {
                id: chatTabs
                readonly property var entries: chatWindowChrome.chatUi.tabs || []
                model: entries.length
                delegate: RoTabButton {
                    required property int index
                    readonly property var modelData: chatTabs.entries[index] || ({})
                    objectName: "sourceChatTab" + modelData.id
                    clip: true
                    x: modelData.x || 0; y: modelData.y || 0
                    width: modelData.width || 0
                    height: modelData.height || 0
                    selected: modelData.active
                    label: root.chatTabLabel(modelData.label)
                    labelSize: 12
                    panelColor: chatWindowChrome.historyColor; activeInk: theme.titleText
                }
            }
        }
        RoChromeButton {
            readonly property var bounds: (chatWindowChrome.chatUi.sourceRects || {}).gear || ({})
            x: bounds.x || 0; y: bounds.y || 0
            width: bounds.width || 0; height: bounds.height || 0
            visible: chatWindowChrome.chatUi.expanded !== false
            pressed: parent.chatUi.configVisible || false
            icon: "option"; titleControl: true
        }

        RoChromeButton {
            readonly property var bounds: (chatWindowChrome.chatUi.sourceRects || {}).stick || ({})
            objectName: "chatDetachButton"
            x: bounds.x || 0; y: bounds.y || 0
            width: bounds.width || 0; height: bounds.height || 0
            visible: chatWindowChrome.chatUi.expanded !== false
            icon: "minimize"; titleControl: true
        }
        RoChromeButton {
            readonly property var bounds: (chatWindowChrome.chatUi.sourceRects || {}).battleOption || ({})
            objectName: "chatBattleOptionsButton"
            x: bounds.x || 0; y: bounds.y || 0; width: bounds.width || 0; height: bounds.height || 0
            visible: chatWindowChrome.chatUi.expanded !== false
            icon: "filter"; titleControl: true
        }
        RoChatContent {
            id: mainChatContent
            historyColor: chatWindowChrome.historyColor
            x: 0; y: 0; width: parent.width; height: parent.height
            fontPixelSize: chatWindowChrome.chatFontSize
            sourceRects: chatWindowChrome.chatUi.sourceRects || ({})
            expanded: chatWindowChrome.chatUi.expanded !== false
        }
    }

    RoMenuSurface {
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
        clip: true
        Repeater {
            id: comboRows
            readonly property var entries: sourceChatCombo.combo.rows || []
            model: entries.length
            delegate: RoMenuRow {
                required property int index
                readonly property var modelData: comboRows.entries[index] ?? ""
                x: 1; y: index * 16
                width: Math.max(0, sourceChatCombo.width - sourceChatComboRail.width - 2)
                height: 16
                selected: index === sourceChatCombo.combo.selection
                label: modelData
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
        id: chatSettings
        objectName: "chatSettings"
        readonly property var dataMap: uiState.chatWindowUi || ({})
        readonly property var controls: dataMap.settings || ({})
        readonly property int sizePx: dataMap.fontPixelSize || 13
        showTitle: false
        visible: uiState.chatWindowVisible && !!dataMap.configVisible
        x: dataMap.configX || 0; y: dataMap.configY || 0
        width: dataMap.configWidth || 304; height: dataMap.configHeight || 238
        RoCharacterHeader { title: "Chat Settings" }
        RoChromeButton {
            readonly property var bounds: chatSettings.controls.close || ({})
            objectName: "chatSettingsClose"
            x: bounds.x || 0; y: bounds.y || 0; width: bounds.width || 0; height: bounds.height || 0
            titleControl: true; label: "X"
        }
        Repeater {
            id: chatTabButtons
            readonly property var entries: chatSettings.controls.tabs || []
            model: entries.length
            delegate: RoTextButton {
                required property int index
                readonly property var modelData: chatTabButtons.entries[index] ?? ({})
                readonly property var tab: (chatSettings.dataMap.tabs || [])[index] || ({})
                x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
                label: root.chatTabLabel(tab.label || ""); primary: !!tab.active; labelBold: primary
            }
        }
        Rectangle {
            x: 12; y: 76; width: parent.width - 24; height: 42
            color: theme.fieldFill; border.color: theme.divider; radius: theme.buttonRadius
            RoLabel {
                x: 10; height: parent.height; verticalAlignment: Text.AlignVCenter
                text: "Text size"; font.weight: Font.DemiBold
            }
            RoLabel {
                x: 202; width: 40; height: parent.height
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                text: chatSettings.sizePx; font.pixelSize: chatSettings.sizePx; color: theme.titleTop
            }
        }
        Repeater {
            id: chatSizeButtons
            readonly property var entries: chatSettings.controls.smaller ? [chatSettings.controls.smaller, chatSettings.controls.larger] : []
            model: entries.length
            delegate: RoTextButton {
                required property int index
                readonly property var modelData: chatSizeButtons.entries[index] || ({})
                x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
                label: index === 0 ? "-" : "+"
                enabled: index === 0 ? chatSettings.sizePx > 11 : chatSettings.sizePx < 18
            }
        }
        Rectangle {
            x: 12; y: 124; width: parent.width - 24; height: 104
            color: theme.fieldFill; border.color: theme.divider; radius: theme.buttonRadius
        }
        Repeater {
            id: chatSliders
            readonly property var entries: chatSettings.controls.focused ? [chatSettings.controls.focused, chatSettings.controls.idle] : []
            model: entries.length
            delegate: RoSlider {
                required property int index
                readonly property var modelData: chatSliders.entries[index] ?? ({})
                x: modelData.x; y: modelData.y; width: modelData.width; height: modelData.height
                minimum: 20; maximum: 100; handleWidth: 14; handleHeight: 18
                value: index === 0 ? chatSettings.dataMap.windowOpacityPercent : chatSettings.dataMap.idleOpacityPercent
                RoLabel {
                    y: -19; text: parent.index === 0 ? "Active opacity" : "Idle opacity"
                    font.weight: Font.DemiBold
                }
                RoLabel {
                    y: -19; anchors.right: parent.right; text: parent.value + "%"
                    color: theme.titleTop; font.weight: Font.DemiBold
                }
            }
        }
    }

    RoMinimap { z: root.windowLayers.map || 0 }

    Item {
        objectName: "statusIconGroup"
        anchors.fill: parent
        visible: (uiState.statusIcons || []).length > 0
        z: 72
        RoRowRepeater {
            id: buffRepeater
            sourceRows: uiState.statusIcons || []
            delegate: Item {
                required property int rowIndex
                readonly property var modelData: buffRepeater.rows[rowIndex] || ({})
                objectName: "statusIcon" + modelData.statusType
                property real tintFraction: statusExpiryTintFraction(modelData)
                x: modelData.x; y: modelData.y
                width: modelData.size; height: modelData.size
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
                        color: theme.titleBottom
                        radius: 8
                    }

                    RoLabel {
                        anchors.centerIn: parent
                        visible: !statusIconImage.visible
                        text: modelData.shortName || "?"
                        color: theme.bodyTop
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
                        color: theme.warning
                        opacity: 0.2 + (0.45 * tintFraction)
                    }
                }
            }
        }
    }

    RoFrame {
        titleLabel: inventoryCaptionLabel
        x: uiState.inventoryX
        y: uiState.inventoryY
        width: uiState.inventoryWidth
        height: uiState.inventoryHeight
        visible: false // Inventory is rendered and operated by RoCommerce.
        RoWindowTitle {
            id: inventoryCaptionLabel
            rightInset: 46
            text: uiState.inventoryData.title || "Inventory"
        }

        Repeater {
            id: inventory_systemButtonsRepeater
            readonly property var entries: uiState.inventoryData.systemButtons || []
            model: entries.length

            delegate: RoChromeButton {
                required property int index
                readonly property var modelData: inventory_systemButtonsRepeater.entries[index] || ({})
                x: (modelData.x || 0) - uiState.inventoryX
                y: (modelData.y || 0) - uiState.inventoryY
                width: modelData.width || 0
                height: modelData.height || 0
                visible: modelData.visible || false
                label: modelData.label || ""
            }
        }

        RoItemPanelBody {
            contents: uiState.inventoryData
            originX: uiState.inventoryX
            originY: uiState.inventoryY
            countName: "inventoryCapacity"
            visible: !uiState.inventoryMini

            RoRowRepeater {
                id: inventoryRepeater
                sourceRows: uiState.inventoryData.slots || []

                delegate: Rectangle {
                    required property int rowIndex
                    readonly property var modelData: inventoryRepeater.rows[rowIndex] || ({})
                    x: modelData.x - uiState.inventoryX
                    y: modelData.y - uiState.inventoryY - 17
                    width: modelData.width
                    height: modelData.height
                    color: "transparent"
                    Rectangle {
                        anchors.fill: parent; anchors.margins: 1; radius: 4
                        color: modelData.hovered ? theme.rowHover : modelData.occupied ? theme.button : theme.rowAlt
                        border.color: modelData.hovered ? theme.focus : theme.divider
                    }

                    Image {
                        id: inventoryIcon
                        anchors.centerIn: parent
                        width: Math.max(1, parent.width - 4)
                        height: Math.max(1, parent.height - 4)
                        fillMode: Image.PreserveAspectFit
                        smooth: uiState.smoothSprites
                        cache: false
                        source: modelData.occupied && (modelData.itemId || 0) > 0 ? root.itemIconSource(modelData.itemId || 0) : ""
                        visible: source !== "" && status === Image.Ready
                    }

                    RoLabel {
                        textFormat: Text.PlainText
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

                    RoLabel {
                        textFormat: Text.PlainText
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
        }
    }

    RoFrame {
        titleLabel: storageCaptionLabel
        x: uiState.storageX
        y: uiState.storageY
        width: uiState.storageWidth
        height: uiState.storageHeight
        z: root.windowLayers.storage || 0
        visible: uiState.storageVisible
        RoWindowTitle {
            id: storageCaptionLabel
            text: uiState.storageData.title || "Kafra Storage"
        }

        Repeater {
            id: storage_systemButtonsRepeater
            readonly property var entries: uiState.storageData.systemButtons || []
            model: entries.length

            delegate: RoChromeButton {
                required property int index
                readonly property var modelData: storage_systemButtonsRepeater.entries[index] || ({})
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

        RoItemPanelBody {
            contents: uiState.storageData
            originX: uiState.storageX
            originY: uiState.storageY
            countName: "storageCapacity"
            visible: !uiState.storageMini

            Rectangle {
                x: 36
                y: 0
                width: parent.width - 56
                height: 18
                color: theme.rowAlt
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: theme.divider }

                RoLabel {
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Item"
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                    font.bold: true
                }

                RoLabel {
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

            RoRowRepeater {
                id: storageRepeater
                sourceRows: uiState.storageData.slots || []

                delegate: Rectangle {
                    required property int rowIndex
                    readonly property var modelData: storageRepeater.rows[rowIndex] || ({})
                    x: modelData.x - uiState.storageX
                    y: modelData.y - uiState.storageY - 17
                    width: modelData.width
                    height: modelData.height
                    color: modelData.hovered ? theme.rowHover : rowIndex % 2 ? theme.button : theme.fieldFill
                    Rectangle {
                        anchors.left: parent.left; width: 2; height: parent.height
                        color: theme.focus; visible: modelData.hovered
                    }

                    Image {
                        id: storageIcon
                        x: 5
                        y: Math.floor((parent.height - height) / 2)
                        width: 20
                        height: 20
                        fillMode: Image.PreserveAspectFit
                        smooth: uiState.smoothSprites
                        cache: false
                        source: modelData.occupied && (modelData.itemId || 0) > 0 ? root.itemIconSource(modelData.itemId || 0) : ""
                        visible: source !== "" && status === Image.Ready
                    }

                    RoLabel {
                        x: 6; width: 18; anchors.verticalCenter: parent.verticalCenter
                        horizontalAlignment: Text.AlignHCenter; color: theme.muted
                        visible: modelData.occupied && !storageIcon.visible
                        text: "?"
                    }
                    RoLabel {
                        x: 32; width: Math.max(0, quantity.x - x - 8)
                        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.occupied ? modelData.label : ""
                        font.pixelSize: 11; elide: Text.ElideRight
                    }

                    RoLabel {
                        id: quantity
                        objectName: "storageQuantity" + rowIndex
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.occupied ? Math.max(1, modelData.count || 0) : ""
                        color: theme.muted
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        font.bold: true
                    }
                }
            }
        }
    }

    RoEquipment {
        x: uiState.equipX; y: uiState.equipY
        width: uiState.equipWidth; height: uiState.equipHeight
        z: root.windowLayers.equip || 0
        visible: uiState.equipVisible
        mini: uiState.equipMini
        info: uiState.equipData
        previewSource: root.equipPreviewSource()
    }

    RoFrame {
        titleLabel: friendPartyCaptionLabel
        id: sourceMessengerFrame
        objectName: "friendPartyPanel"
        readonly property var info: uiState.friendPartyData || ({})
        readonly property bool friends: !info.currentTab
        x: uiState.friendPartyX
        y: uiState.friendPartyY
        width: uiState.friendPartyWidth
        height: uiState.friendPartyHeight
        visible: uiState.friendPartyVisible
        z: uiState.friendPartyData.layer || 0
        RoWindowTitle {
            id: friendPartyCaptionLabel
            text: uiState.friendPartyData.title || "Friend / Party"
        }

        Repeater {
            id: socialButtons
            readonly property var entries: uiState.friendPartyData.systemButtons || []
            model: entries.length

            delegate: RoChromeButton {
                required property int index
                readonly property var modelData: socialButtons.entries[index] || ({})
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

        Item {
            x: 0
            y: 17
            width: parent.width
            height: parent.height - 17

            Repeater {
                id: socialTabs
                readonly property var entries: uiState.friendPartyData.tabs || []
                model: entries.length

                delegate: RoTabButton {
                    panelColor: theme.rowAlt; join: 2; z: 1
                    required property int index
                    readonly property var modelData: socialTabs.entries[index] || ({})
                    x: (modelData.x || 0) - uiState.friendPartyX
                    y: (modelData.y || 0) - uiState.friendPartyY - 17
                    width: modelData.width || 0
                    height: modelData.height || 0
                    selected: !!modelData.active
                    label: modelData.label || ""
                    labelSize: 11
                }
            }

            Rectangle {
                x: 10
                y: 31
                width: parent.width - 20
                height: 18
                color: theme.rowAlt
                border.width: 1
                border.color: theme.buttonBorder

                RoLabel {
                    x: 15
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Name"
                    color: theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    font.bold: true
                }

                RoLabel {
                    x: 110
                    anchors.verticalCenter: parent.verticalCenter
                    text: (uiState.friendPartyData.currentTab || 0) === 0 ? "State" : "Role"
                    color: theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    font.bold: true
                }

                RoLabel {
                    x: 172
                    anchors.verticalCenter: parent.verticalCenter
                    text: (uiState.friendPartyData.currentTab || 0) === 0 ? "Memo" : "Map"
                    color: theme.muted
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            Rectangle {
                x: 10
                y: (sourceMessengerFrame.info.scrollTrackY || 0) - sourceMessengerFrame.y - 18
                width: parent.width - 20
                height: (sourceMessengerFrame.info.scrollTrackHeight || 0) + 2
                clip: true
                color: theme.fieldFill
                border.width: 1
                border.color: theme.buttonBorder

                RoRowRepeater {
                    id: friendRepeater
                    sourceRows: uiState.friendPartyData.rows || []

                    delegate: Rectangle {
                        required property int rowIndex
                        required property int index
                        readonly property var modelData: friendRepeater.rows[rowIndex] || ({})
                        x: (modelData.x || 0) - uiState.friendPartyX - 10
                        y: (modelData.y || 0) - uiState.friendPartyY - 17 - parent.y
                        width: modelData.width || 0
                        height: modelData.height || 0
                        color: modelData.selected ? theme.rowSelected : index % 2 ? theme.button : theme.fieldFill

                        Rectangle {
                            x: 3
                            anchors.verticalCenter: parent.verticalCenter
                            width: 6; height: 6; radius: 3
                            color: Qt.rgba(((modelData.color || 0) >> 16 & 255) / 255,
                                           ((modelData.color || 0) >> 8 & 255) / 255,
                                           ((modelData.color || 0) & 255) / 255,
                                           1.0)
                        }

                        RoLabel {
                            x: 14
                            width: 88
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.name || ""
                            color: theme.ink
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        RoLabel {
                            x: 109
                            width: 50
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.status || ""
                            color: theme.muted
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        RoLabel {
                            x: 171
                            width: parent.width - 175
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.detail || ""
                            color: theme.muted
                            font.family: theme.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                }

                RoScrollBar {
                    x: parent.width - 12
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
                id: socialActions
                readonly property var entries: uiState.friendPartyData.actionButtons || []
                model: entries.length

                delegate: RoChromeButton {
                    z: 1
                    required property int index
                    readonly property var modelData: socialActions.entries[index] || ({})
                    x: (modelData.x || 0) - uiState.friendPartyX
                    y: (modelData.y || 0) - uiState.friendPartyY - 17
                    width: modelData.width || 0
                    height: modelData.height || 0
                    visible: modelData.visible || false
                    label: modelData.label || ""
                    labelSize: 11
                    labelBold: true
                }
            }

            Rectangle {
                x: 10
                y: parent.height - 43
                width: parent.width - 20; height: 34
                radius: theme.buttonRadius; color: theme.rowAlt; border.color: theme.divider
                RoLabel {
                    objectName: "friendPartySummary"
                    x: 9; width: parent.width - (sourceMessengerFrame.friends ? 145 : 18)
                    height: sourceMessengerFrame.info.summarySecondaryValue ? 18 : parent.height
                    verticalAlignment: Text.AlignVCenter
                    text: (sourceMessengerFrame.info.summaryTitle || "") + ": " + (sourceMessengerFrame.info.summaryValue || "")
                    color: theme.ink; font.weight: Font.DemiBold
                    font.pixelSize: sourceMessengerFrame.friends ? 12 : 11
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight
                }
                RoLabel {
                    x: 9; y: 17; width: parent.width - 18; height: 16
                    verticalAlignment: Text.AlignVCenter
                    text: sourceMessengerFrame.info.summarySecondaryValue || ""
                    color: theme.muted; font.pixelSize: 10
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9; elide: Text.ElideRight
                }
            }
        }
        RoNativeButton {
            button: sourceMessengerFrame.info.sourceOptions || ({})
            objectName: "sourceMessengerFriendOptions"
            x: (button.x || 0) - sourceMessengerFrame.x; y: (button.y || 0) - sourceMessengerFrame.y
            visible: !!button.visible
            label: ""
            RoBasicMenuIcon {
                objectName: "friendSettingsGlyph"
                anchors.centerIn: parent; width: 18; height: 18
                icon: "option"; ink: theme.titleTop
            }
        }
    }

    RoFrame {
        objectName: "partySetupPanel"
        z: root.windowLayers.party || 0
        titleLabel: partySetupCaptionLabel
        x: uiState.partySetupX
        y: uiState.partySetupY
        width: uiState.partySetupWidth
        height: uiState.partySetupHeight
        visible: uiState.partySetupVisible
        RoWindowTitle {
            id: partySetupCaptionLabel
            text: uiState.partySetupData.title || "Party Setup"
        }

        Repeater {
            id: partyLabels
            readonly property var entries: uiState.partySetupData.labels || []
            model: entries.length

            delegate: RoLabel {
                required property int index
                readonly property var modelData: partyLabels.entries[index] ?? ({})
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
            id: partyHelpButtons
            readonly property var entries: uiState.partySetupData.helpIcons || []
            model: entries.length

            delegate: RoChromeButton {
                required property int index
                readonly property var modelData: partyHelpButtons.entries[index] || ({})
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

        RoField {
            x: (uiState.partySetupData.nameFieldX || 0) - uiState.partySetupX
            y: (uiState.partySetupData.nameFieldY || 0) - uiState.partySetupY
            width: uiState.partySetupData.nameFieldWidth || 0
            height: uiState.partySetupData.nameFieldHeight || 0
            color: (uiState.partySetupData.showNameEdit || false) ? theme.fieldFill : "transparent"
            border.width: (uiState.partySetupData.showNameEdit || false) ? 1 : 0
            editing: !!uiState.partySetupData.nameFocused
            RoFieldText {
                x: uiState.partySetupData.showNameEdit ? theme.textInset : 0
                text: uiState.partySetupData.nameValue || ""
                elide: parent.editing ? Text.ElideLeft : Text.ElideRight
            }
        }

        Repeater {
            id: partyChoices
            readonly property var entries: uiState.partySetupData.choices || []
            model: entries.length

            delegate: Item {
                required property int index
                readonly property var modelData: partyChoices.entries[index] ?? ({})
                x: (modelData.x || 0) - uiState.partySetupX
                y: (modelData.y || 0) - uiState.partySetupY
                width: modelData.width || 0
                height: modelData.height || 0
                RoCheckBox {
                    anchors.fill: parent
                    exclusive: true
                    enabled: modelData.enabled !== false
                    checked: !!modelData.selected
                    label: modelData.label || ""
                    fitLabel: true
                }
            }
        }

        Repeater {
            id: partySetupButtons
            readonly property var entries: uiState.partySetupData.buttons || []
            model: entries.length

            delegate: RoChromeButton {
                required property int index
                readonly property var modelData: partySetupButtons.entries[index] || ({})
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

        RoTooltip {
            visible: !!(uiState.partySetupData.tooltipText || "")
            x: Math.max(4, Math.min(parent.width - width - 4, ((uiState.partySetupData.tooltipX || 0) - uiState.partySetupX) - Math.floor(width / 2)))
            y: Math.max(4, Math.min(parent.height - height - 4, ((uiState.partySetupData.tooltipY || 0) - uiState.partySetupY) - height - 14))
            width: 248
            text: uiState.partySetupData.tooltipText || ""
            paddingX: 8; paddingY: 6
            labelSize: theme.captionSize
            z: 10
        }
    }

    RoFrame {
        titleLabel: partyInviteCaptionLabel
        z: root.windowLayers.invite || 0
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

        RoWindowTitle {
            id: partyInviteCaptionLabel
            text: uiState.partyInviteData.title || "Party Invitation"
        }

        RoLabel {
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
            id: partyInviteButtons
            readonly property var entries: uiState.partyInviteData.buttons || []
            model: entries.length

            delegate: RoChromeButton {
                required property int index
                readonly property var modelData: partyInviteButtons.entries[index] || ({})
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
        width: visible ? uiState.skillListWidth : (tree.windowWidth || 0)
        height: visible ? uiState.skillListHeight : (tree.windowHeight || 0)
        z: root.windowLayers.skills || 0
        visible: uiState.skillListVisible && !!uiState.skillListData.treeMode
        tree: uiState.skillTreeView
        hoverInfo: uiState.skillTreeHover
    }

    RoFrame {
        titleLabel: skillListCaptionLabel
        x: uiState.skillListX
        y: uiState.skillListY
        width: uiState.skillListWidth
        height: uiState.skillListHeight
        z: root.windowLayers.skills || 0
        visible: uiState.skillListVisible && !uiState.skillListData.treeMode
        RoWindowTitle {
            id: skillListCaptionLabel
            rightInset: 46
            text: uiState.skillListData.title || ""
        }

        Repeater {
            id: skillTitleButtons
            readonly property var entries: uiState.skillListData.systemButtons || []
            model: entries.length

            delegate: RoChromeButton {
                required property int index
                readonly property var modelData: skillTitleButtons.entries[index] || ({})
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

        RoRowRepeater {
            id: skillRows
            sourceRows: uiState.skillListData.rows || []

            delegate: Item {
                required property int rowIndex
                readonly property var modelData: skillRows.rows[rowIndex] || ({})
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

                RoLabel {
                    x: 48
                    y: 3
                    width: parent.width - 88
                    text: modelData.name
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                RoLabel {
                    x: 48
                    y: 18
                    width: 80
                    text: modelData.levelText
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 10
                }

                RoLabel {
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

        RoLabel {
            x: 13
            y: parent.height - 18
            text: uiState.skillListData.skillPointText || ""
            color: theme.focus
            font.family: theme.fontFamily
            font.pixelSize: 11
            font.bold: true
        }

        Repeater {
            id: skillBottomButtons
            readonly property var entries: uiState.skillListData.bottomButtons || []
            model: entries.length

            delegate: RoChromeButton {
                required property int index
                readonly property var modelData: skillBottomButtons.entries[index] || ({})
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
        parent: uiLayer
        objectName: "itemObtainWindow"
        property var noticeData: uiState.itemObtainData
        x: (noticeData.x || 0); y: (noticeData.y || 0)
        width: noticeData.width || 180; height: 32
        visible: !!noticeData.visible; z: noticeData.layer || 0
        showTitle: false
        Image {
            objectName: "itemObtainIcon"
            x: 13; y: 5; width: 24; height: 24
            smooth: uiState.smoothSprites
            source: root.itemIconSource(itemObtain.noticeData.itemId || 0, !!itemObtain.noticeData.identified)
        }
        RoLabel {
            objectName: "itemObtainText"
            x: 41; width: Math.max(0, itemObtain.width - x - 8)
            anchors.verticalCenter: parent.verticalCenter
            lineHeightMode: Text.FixedHeight
            lineHeight: 14
            text: itemObtain.noticeData.styledText || ""
            textFormat: Text.StyledText
            color: "black"
            font.pixelSize: 12
            font.weight: Font.Medium
            font.hintingPreference: Font.PreferNoHinting
            renderType: Text.CurveRendering
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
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
        parent: uiLayer
        x: detailPanel.logicalX
        y: detailPanel.logicalY
        width: detailPanel.logicalWidth
        height: detailPanel.logicalHeight
        visible: detailPanel.presented
        z: detailPanel.detailData.layer || 0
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
            radius: 6; color: theme.button
            border.width: 1
            border.color: theme.buttonBorder

            Image {
                anchors.fill: parent
                anchors.margins: 2
                fillMode: Image.PreserveAspectFit
                smooth: source.toString().startsWith("image://openmidgard/item/") && uiState.smoothSprites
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

        RoLabel {
            objectName: detailPanel.namePrefix+"Name"
            x: root.objectOrEmpty(detailPanel.detailData.nameRect).x || 0
            y: root.objectOrEmpty(detailPanel.detailData.nameRect).y || 0
            width: root.objectOrEmpty(detailPanel.detailData.nameRect).width || 0
            height: root.objectOrEmpty(detailPanel.detailData.nameRect).height || 0
            text: detailPanel.detailData.name || ""
            color: detailPanel.detailData.identified ? theme.ink : theme.muted
            font.family: theme.fontFamily
            font.pixelSize: 12; font.bold: true
            elide: Text.ElideRight
        }

        Rectangle {
            x: itemInfoDescriptionViewport.x; y: itemInfoDescriptionViewport.y - 4
            width: itemInfoDescriptionViewport.width; height: 1; color: theme.divider
        }
        RoFlickable {
            id: itemInfoDescriptionViewport
            objectName: detailPanel.namePrefix+"DescriptionViewport"
            x: root.objectOrEmpty(detailPanel.detailData.descriptionRect).x || 0
            y: root.objectOrEmpty(detailPanel.detailData.descriptionRect).y || 0
            width: root.objectOrEmpty(detailPanel.detailData.descriptionRect).width || 0
            height: root.objectOrEmpty(detailPanel.detailData.descriptionRect).height || 0
            clip: true
            contentHeight: itemInfoViewerColumn.height
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            property double descriptionGeneration: detailPanel.detailData.descriptionGeneration || 0
            onDescriptionGenerationChanged: { cancelFlick(); contentY = 0 }
            Column {
                id: itemInfoViewerColumn
                width: itemInfoDescriptionViewport.contentWidth
                RoRowRepeater {
                    id: detailLines
                    sourceRows: detailPanel.detailData.detailLines || []
                    RoLabel {
                        required property int rowIndex
                        readonly property var modelData: detailLines.rows[rowIndex] ?? ""
                        width: parent.width
                        text: modelData
                        color: theme.ink
                        font.family: theme.fontFamily
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                }
                RoLabel {
                    id: itemInfoDescription
                    objectName: detailPanel.namePrefix+"Description"
                    width: parent.width
                    text: root.roColorTextToRichText(detailPanel.detailData.description || "")
                    textFormat: Text.RichText
                    color: theme.ink
                    font.family: theme.fontFamily
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignTop
                }
            }
        }

        RoRowRepeater {
            id: detailSlots
            sourceRows: detailPanel.detailData.slots || []

            delegate: Rectangle {
                required property int rowIndex
                readonly property var modelData: detailSlots.rows[rowIndex] ?? ({})
                x: (modelData.x || 0) - detailPanel.logicalX
                y: (modelData.y || 0) - detailPanel.logicalY
                width: modelData.width || 0
                height: modelData.height || 0
                radius: 4
                color: !(modelData.available || false)
                    ? theme.rowAlt
                    : ((modelData.occupied || false) ? theme.rowSelected : theme.fieldFill)
                border.width: 1
                border.color: (modelData.occupied || false) ? theme.focus : theme.buttonBorder

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    fillMode: Image.PreserveAspectFit
                    smooth: uiState.smoothSprites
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
        RoTooltip {
            id: detailSlotTooltip
            objectName: detailPanel.namePrefix+"SlotTooltip"
            parent: root
            z: 5000
            visible: detailPanel.presented && !!detailPanel.detailData.slotTooltip
            scale: root.uiScale
            transformOrigin: Item.TopLeft
            width: Math.min(root.width/root.uiScale+6,implicitWidth)
            x: Math.max(-3,Math.min(root.width/root.uiScale-width+3,detailPanel.detailData.slotTooltipX || 0))*root.uiScale
            y: Math.max(-3,Math.min(root.height/root.uiScale-height+3,detailPanel.detailData.slotTooltipY || 0))*root.uiScale
            text: detailPanel.detailData.slotTooltip || ""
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

    GameplayPopup {
        id: skillPanel
        readonly property var info: uiState.skillDescribeData || ({})
        readonly property string description: info.description || ""
        titleLabel: skillDescribeCaptionLabel
        logicalX: uiState.skillDescribeX
        logicalY: uiState.skillDescribeY
        width: uiState.skillDescribeWidth
        height: uiState.skillDescribeHeight
        visible: uiState.skillDescribeVisible
        z: uiState.skillDescribeData.layer || 0
        RoWindowTitle {
            id: skillDescribeCaptionLabel
            text: uiState.skillDescribeData.title || "Skill Information"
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
            x: 10
            y: 27
            width: 48
            height: 48
            radius: 6
            color: theme.fieldFill
            border.color: theme.buttonBorder

            Image {
                anchors.fill: parent
                anchors.margins: 4
                fillMode: Image.PreserveAspectFit
                smooth: false
                cache: false
                source: root.skillIconSource(skillPanel.info.skillId || 0)
            }
        }

        RoLabel {
            x: 68
            y: 24
            width: parent.width - 78
            height: 19
            text: skillPanel.info.name || ""
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 14
            font.weight: Font.Bold
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 11
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        Row {
            id: skillStats
            x: 68
            y: 45
            width: parent.width - 78
            height: 32
            readonly property int columns: skillPanel.info.range > 0 ? 3 : 2
            readonly property bool unlearned: !skillPanel.info.level && !skillPanel.info.spCost

            Repeater {
                model: skillStats.columns

                delegate: Item {
                    required property int index
                    width: skillStats.width / skillStats.columns
                    height: skillStats.height

                    Rectangle {
                        visible: index > 0
                        x: -8
                        y: 3
                        width: 1
                        height: parent.height - 6
                        color: theme.divider
                    }
                    RoLabel {
                        text: index === 0 ? "Level" : index === 2 ? "Range"
                            : skillStats.unlearned ? "Status" : skillPanel.info.passive ? "Type" : "SP cost"
                        color: theme.focus
                        font.pixelSize: 11
                    }
                    RoLabel {
                        y: 14
                        text: index === 0 ? (skillPanel.info.level || 0)
                                + (skillPanel.info.maxLevel > 0 ? " / " + skillPanel.info.maxLevel : "")
                            : index === 2 ? skillPanel.info.range || 0
                            : skillStats.unlearned ? "Unlearned" : skillPanel.info.passive ? "Passive" : skillPanel.info.spCost || 0
                        color: theme.ink
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                }
            }
        }

        Rectangle {
            x: 10
            y: 83
            width: parent.width - 20
            height: 1
            color: theme.divider
        }

        Rectangle {
            objectName: "skillDescriptionViewport"
            x: (uiState.skillDescribeData.descriptionX || 0) - uiState.skillDescribeX
            y: (uiState.skillDescribeData.descriptionY || 0) - uiState.skillDescribeY
            width: uiState.skillDescribeData.descriptionWidth || 0
            height: uiState.skillDescribeData.descriptionHeight || 0
            color: "transparent"
            clip: true

            RoLabel {
                objectName: "skillDescriptionText"
                // Map the native thumb position onto the rendered line height.
                // Font fallback and fractional glyph metrics can change the last line.
                readonly property real scrollRange: (uiState.skillDescribeData.descriptionContentHeight || 0) - parent.height
                readonly property real progress: scrollRange > 0
                    ? Math.min(1, (uiState.skillDescribeData.descriptionScrollOffset || 0) / scrollRange) : 0
                y: -Math.round(progress * Math.max(0, Math.ceil(contentHeight) - parent.height))
                width: parent.width
                text: root.roColorTextToRichText(skillPanel.description)
                textFormat: Text.RichText
                color: theme.ink
                font.family: theme.fontFamily
                font.pixelSize: 12
                wrapMode: Text.NoWrap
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
        objectName: "itemCollectionWindow"
        // Share the detail windows' parent so native focus order controls stacking.
        parent: uiLayer
        titleLabel: itemCollectionCaptionLabel
        x: uiState.itemCollectionX
        y: uiState.itemCollectionY
        width: uiState.itemCollectionWidth
        height: uiState.itemCollectionHeight
        visible: uiState.itemCollectionVisible
        z: uiState.itemCollectionData.layer || 0
        RoWindowTitle {
            id: itemCollectionCaptionLabel
            text: uiState.itemCollectionData.title || "Card illustration"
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
            color: uiState.itemCollectionData.mainUsesIllust ? "transparent" : theme.fieldFill
            border.width: uiState.itemCollectionData.mainUsesIllust ? 0 : 1
            border.color: theme.buttonBorder

            Image {
                objectName: "itemCollectionArtwork"
                anchors.fill: parent
                anchors.margins: 0
                fillMode: Image.PreserveAspectFit
                // Illustrated cards need interpolation at fractional UI scales.
                smooth: uiState.itemCollectionData.mainUsesIllust || uiState.smoothSprites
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
        titleLabel: itemIdentifyCaptionLabel
        x: uiState.itemIdentifyX
        y: uiState.itemIdentifyY
        width: uiState.itemIdentifyWidth
        height: uiState.itemIdentifyHeight
        visible: uiState.itemIdentifyVisible
        z: root.windowLayers.identify || 0
        RoWindowTitle {
            id: itemIdentifyCaptionLabel
            text: uiState.itemIdentifyData.title || "Identify Item"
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

            RoLabel {
                anchors.centerIn: parent
                visible: (uiState.itemIdentifyData.rows || []).length === 0
                text: uiState.itemIdentifyData.emptyText || "No unidentified items available."
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 10
            }

            RoRowRepeater {
                id: identifyRows
                sourceRows: uiState.itemIdentifyData.rows || []

                delegate: Rectangle {
                    required property int rowIndex
                    readonly property var modelData: identifyRows.rows[rowIndex] ?? ({})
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
                            smooth: uiState.smoothSprites
                            cache: false
                            source: root.itemIconSource(modelData.itemId || 0, modelData.identified)
                        }
                    }

                    RoLabel {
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

                    RoLabel {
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
        titleLabel: skillSelectCaptionLabel
        objectName: "skillChoiceWindow"
        x: uiState.skillSelectX
        y: uiState.skillSelectY
        width: uiState.skillSelectWidth
        height: uiState.skillSelectHeight
        visible: uiState.skillSelectVisible
        z: root.windowLayers.choice || 0
        RoWindowTitle {
            id: skillSelectCaptionLabel
            text: uiState.skillSelectData.title || "Select"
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

        RoLabel {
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

            RoLabel {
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

            RoRowRepeater {
                id: skillChoices
                sourceRows: uiState.skillSelectData.rows || []

                delegate: Rectangle {
                    required property int rowIndex
                    required property int index
                    readonly property var modelData: skillChoices.rows[rowIndex] ?? ({})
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
                            smooth: uiState.smoothSprites
                            cache: false
                            source: root.itemIconSource(modelData.itemId || 0, modelData.identified)
                        }
                    }

                    RoLabel {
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

                    RoLabel {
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

        RoRowRepeater {
            id: materialRows
            sourceRows: uiState.skillSelectData.materialSlots || []
            delegate: Rectangle {
                required property int rowIndex
                required property int index
                readonly property var modelData: materialRows.rows[rowIndex] ?? ({})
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
                    smooth: uiState.smoothSprites
                    cache: false
                    source: modelData.itemId ? root.itemIconSource(modelData.itemId, true) : ""
                }
                RoLabel {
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
        titleLabel: itemCompositionCaptionLabel
        objectName: "itemCompositionWindow"
        x: uiState.itemCompositionX
        y: uiState.itemCompositionY
        width: uiState.itemCompositionWidth
        height: uiState.itemCompositionHeight
        visible: uiState.itemCompositionVisible
        z: root.windowLayers.composition || 0
        RoWindowTitle {
            id: itemCompositionCaptionLabel
            text: uiState.itemCompositionData.title || "Compound Item"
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

            RoLabel {
                anchors.centerIn: parent
                visible: (uiState.itemCompositionData.rows || []).length === 0
                text: uiState.itemCompositionData.emptyText || "No equipment can accept this card."
                color: theme.muted
                font.family: theme.fontFamily
                font.pixelSize: 10
            }

            RoRowRepeater {
                id: compositionRows
                sourceRows: uiState.itemCompositionData.rows || []

                delegate: Rectangle {
                    required property int rowIndex
                    readonly property var modelData: compositionRows.rows[rowIndex] ?? ({})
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
                            smooth: uiState.smoothSprites
                            cache: false
                            source: root.itemIconSource(modelData.itemId || 0, modelData.identified)
                        }
                    }

                    RoLabel {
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

                    RoLabel {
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

    Rectangle {
        anchors.fill: parent; z: 89; color: theme.modalScrim
        visible: uiState.loginPanelVisible && uiState.optionVisible
    }
    RoOptions { z: uiState.loginPanelVisible ? 90 : (root.windowLayers.options || 0) }

    GameplayPopup {
        showTitle: false
        logicalX: uiState.shopChoiceX
        logicalY: uiState.shopChoiceY
        width: uiState.shopChoiceWidth
        height: uiState.shopChoiceHeight
        visible: uiState.shopChoiceVisible
        objectName: "shopChoiceWindow"
        z: root.windowLayers.shopChoice || 0
        RoLabel {
            x: 12
            y: 10
            text: uiState.shopChoiceTitle
            color: theme.ink
            font.family: theme.fontFamily
            font.pixelSize: 15
            font.bold: true
        }

        RoLabel {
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
            id: shopActions
            readonly property var entries: uiState.shopChoiceButtons || []
            model: entries.length

            delegate: RoChromeButton {
                systemInk: theme.ink
                required property int index
                readonly property var modelData: shopActions.entries[index] || ({})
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
            spacing: 2

            RoLabel {
                text: uiState.serverPanelData.title || "Select server"
                height: 18
                color: theme.titleTop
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
                        return base
                    }
                    readonly property string detailText: {
                        if (isSelected && !uiState.serverPanelData.characterServers) {
                            return "Selected"
                        }
                        var value = String(uiState.serverEntryDetails[index] || "")
                        if (value.length > 0 && value !== "None") {
                            return value
                        }
                        return ""
                    }

                    width: parent ? parent.width : 0
                    height: 22
                    radius: 5
                    color: isSelected
                        ? theme.rowSelected
                        : (isHovered ? theme.rowHover : theme.fieldFill)
                    border.width: 1
                    border.color: isSelected ? theme.sky : theme.divider
                    clip: true

                    Rectangle {
                        x: 5; anchors.verticalCenter: parent.verticalCenter
                        width: 5; height: 5; rotation: 45
                        color: theme.focus; visible: isSelected
                    }

                    RoLabel {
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

                    RoLabel {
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
        caretVisible: !uiState.optionVisible && !(uiState.chatWindowUi.roomMessage || {}).visible
    }

    RoCharacterSelection {
        x: uiState.charSelectPanelX
        y: uiState.charSelectPanelY
        width: uiState.charSelectPanelWidth
        height: uiState.charSelectPanelHeight
        visible: uiState.charSelectVisible
    }

    RoCharacterCreation {
        objectName: "makeCharacterPanel"
        x: uiState.makeCharPanelX; y: uiState.makeCharPanelY
        width: uiState.makeCharPanelWidth; height: uiState.makeCharPanelHeight
        visible: uiState.makeCharVisible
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

        RoHeader {
            visible: uiState.cutinType === 3
            width: parent.width
            height: 24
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

        RoChromeButton {
            objectName: "cutinCloseButton"
            visible: uiState.cutinType === 3 || uiState.cutinType === 4
            x: parent.width - 21
            y: 3
            width: 18
            height: 18
            label: "X"
            titleControl: uiState.cutinType === 3
            hovered: closeCutinMouse.containsMouse
            pressed: closeCutinMouse.pressed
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
        id: histories
        readonly property var windows: (uiState.chatWindowUi || {}).histories || []
        // Keep the windows and their text delegates alive when only geometry changes.
        model: windows.length
        delegate: Item {
            required property int index
            readonly property var modelData: histories.windows[index] || ({})
            property alias transcriptItem: detachedTranscript
            readonly property point origin: modelData.kind === 1 ? uiState.detachedBattlePosition : uiState.detachedChatPosition
            objectName: "detachedChatHistory" + modelData.kind
            parent: uiLayer
            x: origin.x; y: origin.y
            width: modelData.width; height: modelData.height
            visible: modelData.visible
            z: modelData.layer || 0
            RoFrame { anchors.fill: parent; titleLabel: detachedTitle; ornamentMargin: modelData.kind === 1 ? 76 : 14 }
            Rectangle { x: 1; y: 17; width: Math.max(0,parent.width-2); height: Math.max(0,parent.height-18); color: chatWindowChrome.historyColor }
            RoWindowTitle {
                id: detachedTitle
                clip: true
                objectName: "detachedSourceLabel" + modelData.kind
                x: 6
                rightInset: modelData.kind === 1 ? Math.max(70, parent.width - detachedFilter.x + 4) : 24
                text: root.chatTabLabel(modelData.label || "")
            }
            RoChromeButton { x: parent.width - 18; y: 1; width: 16; height: 15; label: "X"; titleControl: true }
            RoChromeButton { x: parent.width - 65; y: 1; width: 39; height: 15; visible: modelData.kind === 1; label: "Attach"; labelSize: 10 }
            RoChromeButton {
                readonly property var bounds: parent.modelData.battleOption || ({})
                id: detachedFilter
                objectName: "detachedBattleOptionsButton" + parent.modelData.kind
                x: bounds.x || 0; y: bounds.y || 0; width: bounds.width || 0; height: bounds.height || 0
                visible: parent.modelData.kind === 1
                icon: "filter"; titleControl: true
            }
            Item {
                id: detachedViewport
                readonly property var history: parent.modelData
                readonly property var bounds: history.history || ({})
                objectName: "detachedChatViewport" + history.kind
                x: bounds.x || 0; y: bounds.y || 0
                width: bounds.width || 0; height: bounds.height || 0
                clip: true
                RoChatTranscript {
                    id: detachedTranscript
                    anchors.fill: parent
                    anchors.rightMargin: detachedViewport.history.scrollVisible ? 13 : 0
                    entries: detachedViewport.history.rows || []
                    rowPrefix: "detachedChatRow" + detachedViewport.history.kind + "_"
                    fontPixelSize: 12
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
    RoFrame {
        id: chatSwitches
        readonly property var mini: (uiState.chatWindowUi || {}).mini || ({})
        objectName: "detachedChatMini"
        parent: uiLayer
        showTitle: false
        x: mini.x || 0; y: mini.y || 0; width: mini.width || 144; height: mini.height || 42
        visible: !!mini.visible; z: mini.layer || 0
        Repeater {
            model: 2
            delegate: RoTextButton {
                required property int index
                readonly property var info: chatSwitches.mini
                x: index === 0 ? 6 : chatSwitches.width / 2 + 2; y: 6
                width: chatSwitches.width / 2 - 8; height: chatSwitches.height - 12
                primary: index === 0 ? !!info.st : !!info.bt
                labelBold: primary
                RoLabel {
                    objectName: parent.index === 0 ? "chatMiniStLabel" : "chatMiniBtLabel"
                    anchors.fill: parent; anchors.margins: 3; clip: true; elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    text: root.chatTabLabel((parent.index === 0 ? parent.info.stLabel : parent.info.btLabel) || "")
                    color: parent.primary ? theme.titleText : theme.ink; font.weight: Font.DemiBold
                }
            }
        }
    }

    Item {
        id: battleOptionsWindow
        parent: uiLayer
        readonly property var optionData: (uiState.chatWindowUi || {}).battleOptions || ({})
        objectName: "chatBattleOptionsWindow"
        x: optionData.x || 0; y: optionData.y || 0; width: optionData.width || 0; height: optionData.height || 0
        visible: optionData.visible || false; z: optionData.layer || 0
        RoFrame { anchors.fill: parent; titleLabel: battleTitle }
        RoWindowTitle { id: battleTitle; x: 17; rightInset: 19; minimumPixelSize: 9; text: battleOptionsWindow.optionData.title || "" }
        RoChromeButton { x: 2; y: 3; width: 12; height: 12; label: "_"; titleControl: true }
        RoChromeButton { x: parent.width-15; y: 3; width: 12; height: 12; label: "X"; titleControl: true }

        Repeater {
            id: battleChecks
            readonly property var entries: battleOptionsWindow.optionData.rows || []
            model: entries.length
            delegate: Item {
                required property int index
                readonly property var modelData: battleChecks.entries[index] ?? ({})
                x: 25; y: 19+index*20; width: battleOptionsWindow.width-40; height: 20
                objectName: "battleOptionRow"+modelData.index
                Rectangle { anchors.fill: parent; color: "white"; visible: parent.modelData.selected }
                RoCheckBox {
                    objectName: "battleOptionCheck"+parent.modelData.index
                    fitLabel: true
                    labelObjectName: "battleOptionLabel"+parent.modelData.index
                    x: 2; width: parent.width - 4; height: parent.height
                    checked: parent.modelData.enabled
                    label: parent.modelData.text
                }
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
        id: companionPanels
        readonly property var entries: (uiState.chatWindowUi || {}).companionStatus || []
        model: entries.length
        delegate: RoCompanionStatus { required property int index; status: companionPanels.entries[index] || ({}) }
    }
    Repeater {
        parent: uiLayer
        id: companionSkillPanels
        readonly property var entries: (uiState.chatWindowUi || {}).companionSkillLists || []
        model: entries.length
        delegate: RoCompanionSkillList { required property int index; list: companionSkillPanels.entries[index] || ({}) }
    }
    RoPetEggList { parent: uiLayer; eggData: (uiState.chatWindowUi || {}).petEgg || ({}) }
    RoPetTaming { parent: uiLayer; tamingData: (uiState.chatWindowUi || {}).petTaming || ({}) }
    RoChatRoomEntries { parent: uiLayer; titleItems: (uiState.chatWindowUi || {}).roomTitles || []; passwordData: (uiState.chatWindowUi || {}).roomPassword || ({}) }
    RoChatRoom { parent: uiLayer; roomData: (uiState.chatWindowUi || {}).room || ({}) }
    RoWhisperWindows { parent: uiLayer; windows: (uiState.chatWindowUi || {}).whisperWindows || [] }
    RoAutoMessage { parent: uiLayer; editorData: (uiState.chatWindowUi || {}).autoMessage || ({}) }
    RoTipOfTheDay { parent: uiLayer; tipData: (uiState.chatWindowUi || {}).tip || ({}) }
    RoCommandList { parent: uiLayer; commandData: (uiState.chatWindowUi || {}).commandList || ({}) }
    RoSourceHelpBalloon { parent: uiLayer; helpData: (uiState.chatWindowUi || {}).sourceHelp || ({}) }
    Rectangle {
        id: broadcastNotice
        parent: uiLayer
        objectName: "sourceBroadcastNotice"
        readonly property var notice: (uiState.chatWindowUi || {}).sourceBroadcast || ({})
        visible: !!notice.visible && broadcastText.text.length > 0
        z: notice.layer || 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: notice.y || 0
        width: Math.min(Math.max(0, parent.width - 24), Math.ceil(broadcastText.implicitWidth) + 24)
        height: Math.ceil(broadcastText.implicitHeight) + 12
        radius: 5
        // Some servers send dark custom lettering instead of the usual yellow.
        readonly property color ink: notice.fontColor || "#ffff00"
        color: (0.299 * ink.r + 0.587 * ink.g + 0.114 * ink.b) >= 0.5
            ? "#cc242424" : "#d9eeeeee"

        RoLabel {
            id: broadcastText
            objectName: "broadcastText"
            anchors.centerIn: parent
            width: Math.max(0, parent.width - 24)
            text: (broadcastNotice.notice.lines || []).join("\n")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: broadcastNotice.ink
            font.pixelSize: broadcastNotice.notice.fontPixels || 12
            font.weight: Font.DemiBold
        }
    }
    RoFriendOptions { parent: uiLayer; optionData: (uiState.chatWindowUi || {}).friendOptions || ({}) }

}
