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
    // Card text uses the same typography as other small status labels.
    component CardLabel: RoLabel {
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
        Row {
            x: 12; y: 23; spacing: 10
            RoLabel {
                height: 20; verticalAlignment: Text.AlignVCenter
                text: "Skill points  " + (panel.tree.points || 0)
                color: theme.focus; font.pixelSize: 12; font.weight: Font.DemiBold
            }
            Rectangle { y: 3; width: 1; height: 14; color: theme.divider }
            RoLabel {
                height: 20; verticalAlignment: Text.AlignVCenter
                text: "Planned  " + (panel.tree.pending || 0)
                color: panel.tree.pending ? theme.titleTop : theme.muted
                font.pixelSize: 11; font.weight: Font.DemiBold
            }
        }
        RoLabel {
            anchors.right: parent.right; anchors.rightMargin: 12; y: 26
            visible: panel.width > 410
            text: "Drag empty space to pan \u00b7 Wheel to scroll"
            color: theme.muted; font.pixelSize: 10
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
                        ctx.strokeStyle = highlight ? (edge.met ? theme.experience : theme.gold) : theme.buttonBorder
                        ctx.lineWidth = highlight ? 2.5 : 1.4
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
                    readonly property bool jobBlocked: !!modelData.jobBlocked
                    readonly property bool focusedSkill: skillId === panel.hoverId
                    readonly property bool met: modelData.level >= requiredLevel
                    readonly property bool adjustable: modelData.level > 1 && !prerequisite
                    color: jobBlocked ? theme.blockedFill : focusedSkill ? theme.rowHover : modelData.pending ? theme.bodyTop
                        : modelData.locked ? theme.button : theme.fieldFill
                    border.width: prerequisite || focusedSkill || modelData.pending ? 2 : 1
                    border.color: prerequisite ? (met ? theme.experience : theme.gold)
                        : focusedSkill ? theme.focus : modelData.pending ? theme.gold : jobBlocked ? theme.blockedBorder : theme.fieldBorder
                    // Keep icons resident so scrolling never has to request a sprite.
                    Rectangle {
                        x: panel.geometry.iconX; y: panel.geometry.iconY; width: panel.geometry.iconSize; height: panel.geometry.iconSize
                        radius: 4; color: node.jobBlocked ? "transparent" : theme.fieldFill
                        opacity: node.jobBlocked ? 0.58 : 1
                        Image {
                            id: skillIcon
                            anchors.fill: parent; anchors.margins: 2
                            source: "image://openmidgard/skill/" + node.modelData.id
                                + "?symbol=" + encodeURIComponent(node.modelData.symbol)
                                + (node.modelData.learned > 0 && !node.jobBlocked ? "" : "&grey=1")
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
                                x: panel.geometry.iconX + panel.geometry.iconSize + (node.modelData.pending ? 2 : -width)
                                y: panel.geometry.iconY + (node.modelData.pending ? 8 : panel.geometry.iconSize - height)
                                width: node.modelData.pending ? 26 : 12; height: node.modelData.pending ? 16 : 12; radius: height / 2
                                visible: !!(node.modelData.pending || node.modelData.available)
                                color: node.modelData.pending ? theme.glint : theme.focus
                                TreeGlyph {
                                    visible: !node.modelData.pending; extent: 8
                                    source: "image://openmidgard/glyph/plus/" + theme.titleText.toString().slice(1)
                                }
                                CardLabel {
                                    anchors.centerIn: parent
                                    visible: !!node.modelData.pending
                                    text: "+" + (node.modelData.level - node.modelData.learned)
                                    font.family: theme.fontFamily; font.pixelSize: 10; font.weight: Font.Bold
                                    color: theme.ink
                                }
                            }
                            CardLabel {
                                x: 4; y: 2; width: parent.width - 8; height: 27
                                text: node.modelData.name
                                color: node.jobBlocked ? theme.blockedText : node.modelData.locked && !node.prerequisite ? theme.muted : theme.ink
                                font.family: theme.fontFamily; font.pixelSize: 10; font.weight: Font.DemiBold
                                lineHeightMode: Text.FixedHeight; lineHeight: 12
                                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            }
                            LevelArrow {
                                visible: node.adjustable
                                x: panel.geometry.leftX; pointsLeft: true
                                enabled: node.modelData.selected > 1 && !panel.applying
                            }
                            LevelArrow {
                                visible: node.adjustable
                                x: panel.geometry.rightX; pointsLeft: false
                                enabled: node.modelData.selected < node.modelData.level && !panel.applying
                            }
                            CardLabel {
                                x: 3; y: panel.geometry.arrowY; width: parent.width - 6; height: panel.geometry.arrowSize
                                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                font.family: theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
                                text: node.prerequisite ? (node.met ? "Met Lv. " : "Need Lv. ") + node.requiredLevel
                                    : node.adjustable ? node.modelData.selected + " / " + node.modelData.level
                                    : node.modelData.level ? "Lv. " + node.modelData.level
                                    : node.jobBlocked ? "Job locked"
                                    : node.modelData.locked ? "Locked" : "Unlearned"
                                color: node.prerequisite ? (node.met ? theme.online : theme.warning)
                                    : !node.modelData.level && node.jobBlocked ? theme.warning
                                    : !node.modelData.level ? theme.muted
                                    : node.modelData.selected < node.modelData.level ? theme.focus : theme.ink
                            }
                            Rectangle {
                                x: 10; y: parent.height - 9; width: parent.width - 20; height: 3; radius: 1.5
                                color: node.jobBlocked ? theme.blockedTrack : theme.scrollTrack
                                visible: node.modelData.cap > 0
                                Rectangle {
                                    height: parent.height; radius: parent.radius
                                    width: parent.width * Math.min(1, node.modelData.level / Math.max(1, node.modelData.cap))
                                    color: node.modelData.pending ? theme.gold : theme.focus
                                }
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
        Item {
            id: details
            x: 12; y: panel.height - 87; width: panel.width - 24; height: 50
            readonly property var lines: (panel.hoverInfo.tooltip || "").split("\n")
            Rectangle {
                id: jobNotice
                objectName: "earlierJobWarning"
                visible: !panel.applying && (panel.hoverInfo.jobBlocked || (!panel.hoverId && panel.tree.jobWarning) || false)
                anchors.fill: parent; anchors.leftMargin: -4; anchors.rightMargin: -4
                radius: 5; border.color: theme.gold; color: theme.bodyTop
                Rectangle {
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    width: 20; height: 20; radius: 10; color: theme.glint
                    RoLabel { anchors.centerIn: parent; text: "!"; font.pixelSize: 14; font.bold: true }
                }
                RoLabel {
                    x: 35; y: 3; width: parent.width - 40
                    text: "Job locked" + (panel.hoverId ? "  \u00b7  " + details.lines[0] : "")
                    color: theme.warning; font.pixelSize: 12; font.bold: true; elide: Text.ElideRight
                }
                RoLabel {
                    x: 35; y: 19; width: parent.width - 40; height: 30
                    text: "Spend all skill points from your earlier job, then click Apply."
                        + (panel.hoverId && details.lines.length > 1 ? "\n" + details.lines.slice(1).join("  \u00b7  ") : "")
                    font.pixelSize: 11; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                }
            }
            RoLabel {
                visible: !jobNotice.visible
                width: parent.width; height: 17; elide: Text.ElideRight
                text: panel.hoverId ? parent.lines[0] : "Click a skill icon to plan a point"
                color: theme.titleTop; font.weight: Font.DemiBold; font.pixelSize: 11
            }
            RoLabel {
                visible: !jobNotice.visible
                y: 17; width: parent.width; height: 30
                text: panel.hoverId ? [panel.hoverInfo.preview || "", parent.lines.slice(1).join("  \u00b7  ")].filter(Boolean).join("\n")
                    : "Double-click to cast  \u00b7  Right-click for details  \u00b7  Drag to a shortcut"
                color: theme.muted; font.pixelSize: 11
                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            }
        }
        RoLabel {
            x: 12; y: panel.height - 31; height: 24; width: Math.max(0,panel.width - 186)
            verticalAlignment: Text.AlignVCenter
            text: panel.tree.jobWarning ? (jobNotice.visible ? "" : "Job locked") : panel.tree.status || (panel.tree.pending ? "Not applied" : "")
            color: panel.tree.jobWarning ? theme.warning : theme.ink
            font.bold: !!panel.tree.jobWarning; font.pixelSize: 10; elide: Text.ElideRight
        }
        RoTextButton { x: panel.width - 164; y: panel.height - 31; width: 76; height: 24; label: "Apply"; primary: true; enabled: panel.tree.canApply || false }
        RoTextButton { x: panel.width - 84; y: panel.height - 31; width: 76; height: 24; label: "Reset"; enabled: panel.tree.canReset || false }
    }
}
