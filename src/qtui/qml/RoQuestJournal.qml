import QtQuick

Item {
    id: window
    objectName: "questJournalWindow"
    required property var journal
    readonly property int footerTop: journal.footer || 0
    visible: journal.title !== undefined
    x: journal.x || 0
    y: journal.y || 0
    width: journal.width || 0
    height: journal.height || 0
    z: journal.layer || 0
    RoTheme { id: theme }

    // Per-corner radii arrived in Qt 6.7. On older Qt, fill the lower
    // corners of a round rectangle to keep the same straight bottom edge.
    component TopRounded: Rectangle {
        required property int corner
        property color bottomColor: color
        Component.onCompleted: {
            if ("topLeftRadius" in this) {
                this.topLeftRadius = corner
                this.topRightRadius = corner
            } else {
                radius = corner
            }
        }
        Rectangle {
            visible: parent.radius > 0
            anchors.bottom: parent.bottom
            width: parent.width; height: parent.radius
            color: parent.bottomColor
        }
    }
    RoFrame { anchors.fill: parent; titleLabel: journalTitle }
    RoWindowTitle { id: journalTitle; x: 8; rightInset: 40; text: "Quest Journal" }
    RoChromeButton { x: parent.width-36; y: 1; width: 18; height: 16; label: window.journal.collapsed ? "B" : "_"; titleControl: true }
    RoChromeButton { x: parent.width-18; y: 1; width: 18; height: 16; label: "X"; titleControl: true }
    // Match UIQuestWnd's native tab, list and footer hit regions.
    Item {
        anchors.fill: parent
        visible: !window.journal.collapsed
        clip: true
        Rectangle {
            x: 5; y: 34; width: 200
            height: Math.max(0, window.footerTop - y - 4)
            radius: theme.buttonRadius
            color: theme.fieldFill
            border.color: theme.divider
        }
        Row {
            y: theme.titleHeight
            Repeater {
                model: ["Active", "Inactive", "All"]
                delegate: Item {
                    required property int index
                    required property string modelData
                    readonly property bool chosen: window.journal.tab === index
                    width: 68; height: 34 - theme.titleHeight
                    TopRounded {
                        x: 5; y: 1; width: 64; height: parent.height + 1
                        corner: 4
                        color: parent.chosen ? theme.fieldFill : theme.rowAlt
                    }
                    RoLabel {
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: 3
                        text: parent.modelData
                        font.pixelSize: 11
                        font.bold: parent.chosen
                        color: parent.chosen ? theme.focus : theme.muted
                    }
                }
            }
        }
        Column {
            x: 8; y: 34; width: 194
            RoRowRepeater {
                id: questRows
                sourceRows: window.journal.rows || []
                delegate: Item {
                    required property int rowIndex
                    readonly property var modelData: questRows.rows[rowIndex] ?? ({})
                    width: parent.width; height: 22
                    Rectangle {
                        anchors.fill: parent; anchors.topMargin: 2
                        radius: 4
                        color: modelData.selected ? theme.rowSelected : "transparent"
                        Rectangle {
                            x: 9; width: 7; height: 7; rotation: 45
                            anchors.verticalCenter: parent.verticalCenter
                            color: modelData.active ? theme.glint : theme.fieldFill
                            border.color: modelData.active ? theme.gold : theme.disabledText
                        }
                        RoLabel {
                            x: 24; width: parent.width - x - 5
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.title + (modelData.active ? "" : " (Inactive)")
                            color: modelData.selected ? theme.titleTop : modelData.active ? theme.ink : theme.muted
                            font.weight: modelData.selected ? Font.DemiBold : Font.Normal
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
        Item {
            x: 214; y: theme.titleHeight + 6
            width: parent.width - x - 9
            height: Math.max(0, window.footerTop - y - 5)
            visible: !!window.journal.action
            Rectangle {
                anchors.fill: parent
                color: theme.fieldFill
                radius: theme.radius
                border.color: theme.divider
            }
            TopRounded {
                x: 1; y: 1; width: parent.width - 2
                height: 34
                corner: 7; bottomColor: theme.journalPaper
                gradient: Gradient {
                    GradientStop { position: 0; color: theme.journalTop }
                    GradientStop { position: 1; color: theme.journalPaper }
                }
                Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: theme.journalRule }
                // A gold-edged ribbon marks the open entry.
                Rectangle {
                    x: 12; width: 12; height: 20; color: theme.focus
                    Rectangle { y: 3; width: parent.width; height: 2; color: theme.glint }
                    Rectangle { x: 2; y: 16; width: 8; height: 8; rotation: 45; color: theme.journalFold }
                }
                RoLabel {
                    x: 33; width: parent.width - x - 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: window.journal.title || ""
                    color: theme.titleTop
                    font.pixelSize: 15; font.bold: true
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 11
                    elide: Text.ElideRight
                }
            }
            RoLabel {
                id: expiry
                x: 12; y: 39; width: parent.width - 24
                text: window.journal.expiry || ""
                color: text.startsWith("Expired") ? theme.warning : theme.muted
                font.pixelSize: 11
            }
            RoLabel {
                x: 12; y: expiry.text ? 55 : 43; width: parent.width - 24
                height: Math.max(0, goals.y - y - 2)
                text: window.journal.description || ""
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                clip: true
                font.pixelSize: 12
            }
            Column {
                id: goals
                x: 10; width: parent.width - 20
                y: window.journal.description ? parent.height - height - 6 : expiry.text ? 60 : 46
                visible: entries.count > 0
                RoLabel {
                    height: entries.count ? 18 : 0
                    text: "Objectives"
                    color: theme.titleBottom; font.bold: true; font.pixelSize: 11
                }
                RoRowRepeater {
                    id: entries
                    sourceRows: window.journal.objectives || []
                    delegate: Item {
                        required property int rowIndex
                        readonly property string modelData: entries.rows[rowIndex] ?? ""
                        // UIQuestWnd appends the counters after a double space.
                        readonly property int splitAt: modelData.lastIndexOf("  ")
                        readonly property string counter: splitAt < 0 ? "" : modelData.slice(splitAt + 2)
                        readonly property var amounts: counter.split(" / ")
                        readonly property real progress: Number(amounts[1]) > 0
                            ? Math.min(1, Number(amounts[0]) / Number(amounts[1])) : 0
                        width: parent.width
                        height: window.height < 270 ? 19 : 24
                        Rectangle {
                            anchors.fill: parent; anchors.bottomMargin: 2
                            color: theme.button
                            radius: 4
                            Rectangle {
                                width: parent.width * progress; height: parent.height
                                radius: 4
                                color: progress === 1 ? theme.completedFill : theme.rowSelected
                            }
                            RoLabel {
                                x: 6; width: parent.width - countText.width - 20
                                anchors.verticalCenter: parent.verticalCenter
                                font.pixelSize: 12; elide: Text.ElideRight
                                text: splitAt < 0 ? modelData : modelData.slice(0, splitAt)
                            }
                            RoLabel {
                                id: countText
                                anchors.right: parent.right; anchors.rightMargin: 7
                                anchors.verticalCenter: parent.verticalCenter
                                color: theme.focus; font.bold: true; font.pixelSize: 11
                                text: counter
                            }
                        }
                    }
                }
            }
        }
        Column {
            x: 205; width: parent.width - x
            y: (window.footerTop + theme.titleHeight - height) / 2
            visible: !window.journal.action
            spacing: 6
            Item {
                width: 52; height: 38
                anchors.horizontalCenter: parent.horizontalCenter
                Repeater {
                    model: 2
                    delegate: Rectangle {
                        required property int index
                        x: index * 25; y: 3
                        width: 26; height: 31
                        radius: 4; rotation: index ? -7 : 7
                        color: theme.fieldFill; border.color: theme.bodyBorder
                        Rectangle { x: 5; y: 8; width: 16; height: 2; color: theme.divider }
                        Rectangle { x: 5; y: 14; width: 13; height: 2; color: theme.divider }
                        Rectangle { x: 5; y: 20; width: 15; height: 2; color: theme.divider }
                        Rectangle { visible: index === 1; x: 15; width: 5; height: 14; color: theme.gold }
                    }
                }
            }
            RoLabel {
                anchors.horizontalCenter: parent.horizontalCenter
                text: ["No active quests", "No inactive quests", "No quests"][window.journal.tab || 0]
                color: theme.muted; font.bold: true; font.pixelSize: 13
            }
        }
        RoTextButton { x: 8; y: window.footerTop; width: 78; height: 26; label: "Previous"; visible: !!window.journal.previous; labelSize: 11 }
        RoTextButton { x: 110; y: window.footerTop; width: 87; height: 26; label: "Next"; visible: !!window.journal.next; labelSize: 11 }
        RoTextButton {
            x: 219; y: window.footerTop; width: 100; height: 26
            visible: !!window.journal.action; label: window.journal.action || ""
            primary: label === "Activate"
        }
        RoLabel {
            anchors.right: parent.right; anchors.rightMargin: 21
            y: window.footerTop; height: 26
            verticalAlignment: Text.AlignVCenter
            visible: !!window.journal.action
            text: window.journal.action === "Activate" ? "Inactive" : "Active"
            color: window.journal.action === "Activate" ? theme.muted : theme.online
            font.pixelSize: 11; font.bold: true
        }
        RoResizeGrip { anchors.right: parent.right; anchors.bottom: parent.bottom }
    }
}
