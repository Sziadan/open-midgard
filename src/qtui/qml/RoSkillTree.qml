import QtQuick 2.15

RoFrame {
    titleLabel: windowCaption
    id: panel
    RoTheme { id: theme }
    property var tree: ({})
    property var hoverInfo: ({})
    readonly property int scrollX: tree.scrollX || 0
    readonly property int scrollY: tree.scrollY || 0
    readonly property bool applying: !!tree.applying
    readonly property int hoverId: hoverInfo.id || 0
    readonly property var levels: hoverInfo.levels || ({})
    // The menu reset clears the tree before the last delegates are removed.
    readonly property var geometry: tree.geometry || ({
        width: 0, height: 0, iconX: 0, iconY: 0, iconSize: 0,
        leftX: 0, rightX: 0, arrowY: 0, arrowSize: 0
    })
    // Each card supplies its colors and fonts from the panel's theme.
    // Avoid a separate RoTheme instance for every piece of card text.
    component CardLabel: Text {
        textFormat: Text.PlainText
        font.weight: Font.Normal
    }
    // Cache one raster per symbol/color instead of painting a Canvas per card.
    // The paths use the same 32px grid and strokes as RoButtonIcon.
    component TreeGlyph: Image {
        property real extent: 10
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2
        width: 32; height: 32
        scale: Math.max(0, Math.min(extent, parent.width - 2, parent.height - 2)) / 20
    }
    component LevelArrow: Rectangle {
        required property bool pointsLeft
        width: panel.geometry.arrowSize; height: width
        y: panel.geometry.arrowY
        radius: theme.buttonRadius; antialiasing: true
        color: enabled ? theme.button : theme.rowAlt
        border.width: 1; border.color: theme.buttonBorder
        TreeGlyph {
            source: "image://openmidgard/glyph/" + (parent.pointsLeft ? "left/" : "right/")
                    + (parent.enabled ? theme.ink : theme.disabledText).toString().slice(1)
        }
    }
    RoLabel {
        id: windowCaption
        x: 12; y: 2; width: parent.width - 54
        text: panel.tree.title || "Skill Tree"
        color: theme.titleText
        font.family: theme.fontFamily; font.pixelSize: theme.titleSize; font.weight: Font.DemiBold
        elide: Text.ElideRight
    }
    RoChromeButton { x: panel.width - 34; y: 2; width: 14; height: 13; label: panel.tree.collapsed ? "B" : "_" }
    RoChromeButton { x: panel.width - 18; y: 2; width: 14; height: 13; label: "X" }
    Item {
        visible: !panel.tree.collapsed
        anchors.fill: parent
        RoLabel {
            x: 12; y: 27
            text: "Available " + (panel.tree.points || 0) + "  /  Planned " + (panel.tree.pending || 0)
            color: theme.ink
            font.family: theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
        }
        RoLabel {
            anchors.right: parent.right; anchors.rightMargin: 12; y: 28
            visible: panel.width > 570
            text: "Drag empty space to pan · Wheel to scroll"
            color: theme.muted
            font.family: theme.fontFamily; font.pixelSize: 10
        }
        Rectangle {
            id: viewport
            x: 8; y: 50; width: panel.width - 16; height: Math.max(1, panel.height - 142)
            color: theme.rowAlt
            radius: 6; border.width: 1; border.color: theme.fieldBorder
            clip: true
            Canvas {
                id: connections
                anchors.fill: parent
                // Read the QVariantList once per layout. Repeated property lookups
                // through its Qt wrappers are expensive inside the paint loop.
                readonly property var edges: {
                    const source = panel.tree.edges || []
                    const result = []
                    for (let i = 0; i < source.length; ++i) {
                        const e = source[i]
                        // Connections only travel downwards, with a small arrowhead.
                        if (Math.min(e.y1, e.y2) > height + 12 || Math.max(e.y1, e.y2) < -12) continue
                        result.push({ x1: e.x1, y1: e.y1, x2: e.x2, y2: e.y2, detour: e.detour,
                                      met: e.met, childId: e.childId, parentId: e.parentId })
                    }
                    return result
                }
                // Cards with no visible prerequisite path share the same canvas.
                readonly property string highlights: {
                    const levels = panel.levels
                    const id = panel.hoverId
                    let mask = ""
                    for (const edge of edges) {
                        const active = (edge.childId === id || levels[edge.childId] !== undefined)
                            && levels[edge.parentId] !== undefined
                        mask += active ? "1" : "0"
                    }
                    return mask
                }
                onHighlightsChanged: requestPaint()
                onEdgesChanged: requestPaint()
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset(); ctx.clearRect(0,0,width,height)
                    for (let i = 0; i < edges.length; ++i) {
                        const edge = edges[i]
                        const highlight = highlights[i] === "1"
                        ctx.strokeStyle = highlight ? (edge.met ? theme.experience : theme.gold) : theme.scrollThumb
                        ctx.lineWidth = highlight ? 3 : 1.2
                        const middle = (edge.y1 + edge.y2) / 2
                        ctx.beginPath(); ctx.moveTo(edge.x1,edge.y1)
                        if (edge.detour) {
                            // Bypass intermediate cards using the column gutter.
                            const gutter = edge.x2 + panel.geometry.width / 2 + 7
                            ctx.lineTo(edge.x1,edge.y1+8)
                            ctx.lineTo(gutter,edge.y1+8)
                            ctx.lineTo(gutter,edge.y2-8)
                            ctx.lineTo(edge.x2,edge.y2-8)
                            ctx.lineTo(edge.x2,edge.y2)
                        } else {
                            ctx.bezierCurveTo(edge.x1,middle,edge.x2,middle,edge.x2,edge.y2)
                        }
                        ctx.moveTo(edge.x2-3,edge.y2-4)
                        ctx.lineTo(edge.x2,edge.y2)
                        ctx.lineTo(edge.x2+3,edge.y2-4)
                        ctx.stroke()
                    }
                }
            }
            Repeater {
                id: skillNodes
                model: uiState.skillCardModel
                delegate: Rectangle {
                    id: node
                    required property int index
                    required property var cardData
                    readonly property var modelData: cardData || ({})
                    readonly property int skillId: modelData.id || 0
                    readonly property bool inViewport: y + height >= -2 && y <= viewport.height + 2
                        && x + width >= -2 && x <= viewport.width + 2
                    readonly property int requiredLevel: panel.levels[skillId] || 0
                    readonly property bool prerequisite: panel.levels[skillId] !== undefined
                    x: modelData.x - panel.scrollX; y: modelData.y - panel.scrollY
                    width: panel.geometry.width; height: panel.geometry.height
                    radius: 6
                    color: skillId === panel.hoverId ? theme.rowHover : theme.fieldFill
                    border.width: node.prerequisite || modelData.available || modelData.pending ? 2 : 1
                    border.color: node.prerequisite ? theme.gold : modelData.pending ? theme.warning
                        : modelData.available ? theme.focus : theme.fieldBorder
                    // Keep icons resident so scrolling never has to request a sprite.
                    Rectangle {
                        x: panel.geometry.iconX; y: panel.geometry.iconY; width: panel.geometry.iconSize; height: panel.geometry.iconSize
                        radius: 4; color: theme.bodyTop
                        border.width: node.modelData.available ? 2 : 1
                        border.color: node.modelData.available ? theme.focus : theme.buttonBorder
                        Image {
                            id: skillIcon
                            anchors.fill: parent; anchors.margins: 2
                            source: "image://openmidgard/skill/" + node.modelData.id
                                + "?symbol=" + encodeURIComponent(node.modelData.symbol)
                                + (node.modelData.learned > 0 ? "" : "&grey=1")
                            fillMode: Image.PreserveAspectFit; smooth: false
                        }
                        // Avoid constructing six SVG paths for every successful sprite.
                        Loader {
                            anchors.centerIn: parent; width: 24; height: 24
                            active: node.inViewport && skillIcon.status !== Image.Ready
                            sourceComponent: RoBasicMenuIcon {
                                icon: "skill"; ink: theme.disabledText
                            }
                        }
                    }
                    // Build controls on first entry, then keep them for reverse
                    // scrolling. The clipped viewport still owns visibility.
                    Loader {
                        anchors.fill: parent
                        active: false
                        readonly property bool inViewport: node.inViewport
                        onInViewportChanged: if (inViewport) active = true
                        Component.onCompleted: if (inViewport) active = true
                        sourceComponent: Item {
                            Rectangle {
                                x: panel.geometry.iconX + panel.geometry.iconSize - width
                                y: panel.geometry.iconY + panel.geometry.iconSize - height
                                width: 11; height: 11; radius: 4
                                visible: !!(node.modelData.pending || node.modelData.available || node.modelData.locked)
                                color: node.modelData.pending || node.modelData.jobBlocked ? theme.warning : theme.focus
                                TreeGlyph {
                                    source: "image://openmidgard/glyph/"
                                            + (node.modelData.pending || node.modelData.available ? "plus/" : "cross/")
                                            + theme.titleText.toString().slice(1)
                                    extent: 7
                                }
                            }
                            CardLabel {
                                x: 4; y: 2; width: parent.width - 8; height: 26
                                text: node.modelData.name
                                color: theme.ink
                                font.family: theme.fontFamily; font.pixelSize: 10; font.weight: Font.DemiBold
                                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                                horizontalAlignment: Text.AlignHCenter
                            }
                            LevelArrow { x: panel.geometry.leftX; pointsLeft: true; enabled: node.modelData.level > 0 && !panel.applying }
                            LevelArrow { x: panel.geometry.rightX; pointsLeft: false; enabled: node.modelData.level > 0 && !panel.applying }
                            Row {
                                x: 26; y: panel.geometry.arrowY + 3; width: 52; spacing: 3
                                CardLabel {
                                    width: 18; horizontalAlignment: Text.AlignRight
                                    text: node.modelData.selected
                                    color: node.modelData.selected < node.modelData.level ? theme.warning : theme.ink
                                    font.family: theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
                                }
                                CardLabel { text: "/"; color: theme.ink; font.family: theme.fontFamily; font.pixelSize: 11 }
                                CardLabel {
                                    text: node.modelData.level
                                    color: node.modelData.pending ? theme.warning : theme.ink
                                    font.family: theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
                                }
                            }
                            CardLabel {
                                x: 4; y: 86; width: parent.width - 8
                                text: node.requiredLevel > 0 ? (node.modelData.level + " / " + node.requiredLevel + " required")
                                    : node.modelData.jobBlocked ? "Earlier-job points first"
                                    : node.modelData.pending ? "Unapplied" : node.modelData.available ? "Point available"
                                    : node.modelData.passive ? "Passive" : node.modelData.locked ? "Locked" : ""
                                horizontalAlignment: Text.AlignHCenter
                                color: node.requiredLevel > node.modelData.level ? theme.warning : theme.muted
                                font.family: theme.fontFamily; font.pixelSize: 8
                            }
                        }
                    }
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom; height: 3; radius: 1
                visible: (panel.tree.contentWidth || 0) > viewport.width
                width: Math.max(16, viewport.width * viewport.width / Math.max(1,panel.tree.contentWidth || 1))
                x: (viewport.width - width) * (panel.tree.scrollX || 0) / Math.max(1,(panel.tree.contentWidth || 0) - viewport.width)
                color: theme.scrollThumb
            }
            Rectangle {
                anchors.right: parent.right; width: 3; radius: 1
                visible: (panel.tree.contentHeight || 0) > viewport.height
                height: Math.max(16, viewport.height * viewport.height / Math.max(1,panel.tree.contentHeight || 1))
                y: (viewport.height - height) * (panel.tree.scrollY || 0) / Math.max(1,(panel.tree.contentHeight || 0) - viewport.height)
                color: theme.scrollThumb
            }
        }
        RoLabel {
            x: 12; y: panel.height - 85; width: panel.width - 24; height: 46
            text: panel.hoverInfo.tooltip || panel.tree.status || "Click to plan a point. Double-click to use the selected level. Right-click for details."
            color: theme.muted
            font.family: theme.fontFamily; font.pixelSize: 10
            wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
        }
        RoLabel {
            x: 12; y: panel.height - 26; width: Math.max(0,panel.width - 186)
            text: panel.tree.applying ? "Applying…" : (panel.tree.status || "Changes are not applied yet.")
            color: theme.ink
            font.family: theme.fontFamily; font.pixelSize: 10; elide: Text.ElideRight
        }
        RoTextButton { x: panel.width - 164; y: panel.height - 31; width: 76; height: 24; label: "Apply"; enabled: panel.tree.canApply || false }
        RoTextButton { x: panel.width - 84; y: panel.height - 31; width: 76; height: 24; label: "Reset"; enabled: panel.tree.canReset || false }
    }
}
