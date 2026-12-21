import QtQuick 2.15

RoFrame {
    titleLabel: guildCaption
    id: panel
    objectName: "guildWindowPanel"
    property bool nativeInteractive: true
    RoTheme { id: theme }
    property var guildData: uiState.guildWindow
    property var selectedCharacter: 0
    property var expelTarget: null
    readonly property var selectedMember: (guildData.members || []).find(row => row.character === selectedCharacter)
    readonly property bool canExpel: !!guildData.isMaster || !!(guildData.permissions & 0x10)
    property string confirmation: ""
    property string feedback: ""
    property bool departureFailed: false
    onConfirmationChanged: departureFailed = false
    visible: !!guildData.visible
    x: guildData.x ?? 40
    y: guildData.y ?? 65
    width: guildData.width || 720
    height: guildData.height || 470
    z: 30
    onVisibleChanged: { confirmation = ""; feedback = ""; selectedCharacter = 0; expelTarget = null }
    focus: visible
    Keys.onEscapePressed: function(event) {
        uiState.guildAction(panel.guildData.rankChooser || panel.guildData.emblemChooser ? "closeGuildCombo" : "close", {})
        event.accepted = true
    }

    component PositionEditor: TextInput {
        id: editor
        anchors.fill: parent
        leftPadding: theme.textInset
        rightPadding: theme.textInset
        verticalAlignment: TextInput.AlignVCenter
        font.family: theme.fontFamily
        font.pixelSize: 12
        color: theme.ink
        selectionColor: theme.focus
        selectedTextColor: theme.selectionText
        readOnly: !panel.guildData.isMaster || !(panel.guildData.menuFlags & 0x02)
        clip: true
        selectByMouse: true
        activeFocusOnPress: !readOnly
        // Keep focus on the editor even when the offscreen panel took focus
        // on press. The passive tap handler leaves selection and flicks to Qt.
        TapHandler {
            enabled: !editor.readOnly
            onTapped: editor.forceActiveFocus(Qt.MouseFocusReason)
        }
        cursorVisible: activeFocus && !readOnly
        // Older Qt 6 runtimes need an explicit Component inside an inline type.
        cursorDelegate: Component {
            RoCaret {
                objectName: editor.objectName + "Caret"
                width: 2
                active: editor.activeFocus && !editor.readOnly
                position: editor.cursorPosition
                value: editor.text
            }
        }
    }

    component GuildButton: RoTextButton {
        signal clicked()
        width: 94; height: 26
        labelSize: 11
        MouseArea { anchors.fill: parent; enabled: parent.enabled; hoverEnabled: true
            onEntered: parent.hovered = true
            onExited: { parent.hovered = false; parent.pressed = false }
            onPressed: parent.pressed = true
            onReleased: parent.pressed = false
            onClicked: parent.clicked()
        }
    }
    MouseArea {
        objectName: "guildDragHeader"
        x: 0; y: 0; width: parent.width - 30; height: theme.titleHeight
        property point start
        property point origin
        onPressed: function(mouse) { start = mapToItem(panel.parent, mouse.x, mouse.y); origin = Qt.point(panel.x, panel.y) }
        onReleased: uiState.guildAction("finishMove", {})
        onPositionChanged: function(mouse) {
            if (pressed) { var p = mapToItem(panel.parent, mouse.x, mouse.y); uiState.guildAction("move", {x: origin.x + p.x - start.x, y: origin.y + p.y - start.y}) }
        }
    }
    RoWindowTitle { id: guildCaption; objectName: "guildWindowTitle"; text: "Guild" }
    RoChromeButton { objectName: "guildCloseButton"; x: parent.width-18; y: 2; width: 15; height: 13; label: "X"; titleControl: true
        MouseArea { anchors.fill: parent; onClicked: uiState.guildAction("close", {}) }
    }

    Rectangle {
        x: 8; y: 55; width: parent.width - 16; height: Math.max(0, parent.height - y - 6)
        color: theme.fieldFill; border.color: theme.buttonBorder; radius: theme.buttonRadius
    }
    Row {
        x: 12; y: 30; spacing: 4
        Repeater {
            model: ["Overview", "Members", "Positions", "Skills", "Relations", "Expulsions"]
            RoTabButton {
                required property int index
                required property string modelData
                objectName: "guildTab" + index
                width: 108; height: 26; interactive: true; label: modelData; selected: (panel.guildData.tab || 0) === index
                enabled: index === 0 || index === 4 || (index === 1 && !!(panel.guildData.menuFlags & 0x01)) || (index === 2 && !!(panel.guildData.menuFlags & 0x02)) || (index === 3 && !!(panel.guildData.menuFlags & 0x04)) || (index === 5 && !!(panel.guildData.menuFlags & 0x10))
                onClicked: { panel.feedback = ""; uiState.guildAction("tab", {tab: index}) }
            }
        }
    }
    RoLabel {
        visible: !panel.guildData.joined
        anchors.centerIn: parent
        width: parent.width - 64
        text: "You are not in a guild.\n\nCreate one with /guild \"Guild Name\", or accept a guild invitation."
        horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
        color: theme.muted; font.family: theme.fontFamily; font.pixelSize: 14
    }
    Item {
        x: 14; y: 68; width: parent.width - 28; height: parent.height - 116
        visible: !!panel.guildData.joined
        RoFlickable {
            id: guildScroll
            objectName: "guildScroll"
            enabled: panel.confirmation === ""
            readonly property int currentTab: panel.guildData.tab || 0
            onMovementStarted: {
                if (panel.guildData.rankChooser || panel.guildData.emblemChooser)
                    uiState.guildAction("closeGuildCombo", {})
            }
            onCurrentTabChanged: { cancelFlick(); contentY = 0 }
            flickableDirection: Flickable.VerticalFlick
            anchors.fill: parent; clip: true; contentHeight: content.height
            Column {
                id: content; width: parent.width; spacing: 10
                Column {
                    visible: (panel.guildData.tab || 0) === 0
                    width: parent.width; spacing: 10
                    Row {
                        width: parent.width; spacing: 14
                        Rectangle { width: 64; height: 64; radius: 6; color: theme.rowAlt
                            objectName: "guildEmblemButton"
                            border.width: emblemMouse.containsMouse ? 1 : 0
                            border.color: theme.gold
                            Image { anchors.centerIn: parent; width: 48; height: 48; source: panel.guildData.emblem || ""; smooth: false }
                            RoLabel { anchors.centerIn: parent; visible: !panel.guildData.emblem; text: panel.guildData.isMaster ? "+\nEmblem" : "Emblem"; horizontalAlignment: Text.AlignHCenter; color: theme.muted; font.pixelSize: 11 }
                            MouseArea { id: emblemMouse; anchors.fill: parent; enabled: !!panel.guildData.isMaster; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    const point = mapToItem(panel, 0, height)
                                    uiState.guildAction("openEmblemList", {x: Math.round(point.x), y: Math.round(point.y)})
                                }
                            }
                            RoLabel { visible: emblemMouse.containsMouse; anchors.top: parent.bottom; anchors.topMargin: 2; width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; text: "Choose local emblem"; color: theme.ink; font.pixelSize: 10 }
                        }
                        Column { width: Math.max(0, parent.width - 78); spacing: 6
                            RoLabel { width: parent.width; wrapMode: Text.Wrap; text: panel.guildData.name || "Guild"; font.family: theme.fontFamily; font.pixelSize: 22; font.bold: true; color: theme.ink }
                            GuildButton {
                                objectName: "guildBrowseEmblem"
                                visible: !!panel.guildData.isMaster
                                label: "Browse emblems…"
                                width: 130
                                onClicked: uiState.guildAction("emblem", {})
                            }
                            RoLabel { width: parent.width; wrapMode: Text.Wrap; text: "Level " + (panel.guildData.level || 0) + "   ·   " + (panel.guildData.online || 0) + " online / " + (panel.guildData.capacity || 0) + " members"; color: theme.muted; font.pixelSize: 12 }
                            RoLabel { width: parent.width; wrapMode: Text.Wrap; text: "Guild master: " + (panel.guildData.master || "—") + "     Average level: " + (panel.guildData.averageLevel || 0); color: theme.ink; font.pixelSize: 12 }
                        }
                    }
                    RoGauge { width: parent.width; height: 18; value: panel.guildData.exp || 0; maximum: panel.guildData.nextExp || 1; showText: false; fillColor: theme.gold }
                    RoLabel { width: parent.width; wrapMode: Text.Wrap; text: "Guild experience  " + (panel.guildData.exp || 0) + " / " + (panel.guildData.nextExp || 0) + "     ·     Territory: " + (panel.guildData.territory || "None"); color: theme.muted; font.pixelSize: 11 }
                    RoLabel { text: "Guild notice"; color: theme.ink; font.bold: true; font.pixelSize: 13 }
                    RoField { width: parent.width; height: 30; editing: noticeSubject.activeFocus && !noticeSubject.readOnly
                        TextInput { selectionColor: theme.focus; selectedTextColor: theme.selectionText; id: noticeSubject; objectName: "guildNoticeSubject"; anchors.fill: parent; anchors.leftMargin: theme.textInset; anchors.rightMargin: theme.textInset; verticalAlignment: TextInput.AlignVCenter; text: panel.guildData.subject || ""; readOnly: !panel.guildData.isMaster || !(panel.guildData.menuFlags & 0x80); color: theme.ink; font.family: theme.fontFamily; font.pixelSize: 12; clip: true; selectByMouse: true; maximumLength: 59 }
                    }
                    RoField { width: parent.width; height: Math.max(84, noticeBody.contentHeight + 2*theme.textInset); editing: noticeBody.activeFocus && !noticeBody.readOnly
                        TextEdit { selectionColor: theme.focus; selectedTextColor: theme.selectionText; id: noticeBody; objectName: "guildNoticeBody"; anchors.fill: parent; anchors.margins: theme.textInset; text: panel.guildData.notice || ""; readOnly: !panel.guildData.isMaster || !(panel.guildData.menuFlags & 0x80); color: theme.ink; font.family: theme.fontFamily; font.pixelSize: 12; wrapMode: TextEdit.Wrap; selectByMouse: true; clip: true }
                    }
                    GuildButton { visible: !!panel.guildData.isMaster && !!(panel.guildData.menuFlags & 0x80); label: "Save notice"; onClicked: { uiState.guildAction("notice", {subject: noticeSubject.text, body: noticeBody.text}); panel.feedback = "Notice requested; waiting for the server." } }
                    RoLabel { visible: !panel.guildData.loaded; text: "Loading guild information…"; color: theme.muted; font.pixelSize: 12 }
                }
                Column {
                    id: memberList
                    visible: panel.guildData.tab === 1
                    width: parent.width; spacing: 2
                    Row { id: memberHeader; height: 26; x: 6; spacing: 6
                        Repeater { model: [{label:"CHARACTER / JOB",size:216},{label:"RANK",size:166},{label:"LEVEL",size:44},{label:"STATUS",size:72},{label:"CONTRIBUTION",size:100}]
                            RoLabel { required property var modelData; width: modelData.size; text: modelData.label; color: theme.muted; font.pixelSize: 10; font.bold: true }
                        }
                    }
                    Repeater {
                        id: memberRepeater
                        readonly property var entries: panel.guildData.tab === 1 ? panel.guildData.members || [] : []
                        model: entries.length
                        Loader {
                            id: memberSlot
                            required property int index
                            width: content.width; height: 40
                            // Fixed slots keep the full scroll range and alternating row colors.
                            // One extra row keeps a moving viewport populated at either edge.
                            // Column assigns y during polish, after delegate creation.
                            readonly property int stride: height + memberList.spacing
                            readonly property real rowTop: memberList.y + memberHeader.height + memberList.spacing + index * stride
                            active: rowTop + height >= guildScroll.contentY - stride
                                && rowTop <= guildScroll.contentY + guildScroll.height + stride
                            sourceComponent: Rectangle {
                                readonly property var modelData: memberRepeater.entries[memberSlot.index] || ({})
                                readonly property bool rankEditable: !!panel.guildData.canChangeMemberRank && modelData.position > 0 && modelData.name !== panel.guildData.master
                                objectName: "guildMemberRow" + modelData.character
                                width: content.width; height: 40; radius: 4; color: panel.selectedCharacter === modelData.character ? theme.rowSelected : memberSlot.index % 2 ? theme.rowAlt : theme.bodyTop
                                Row { anchors.fill: parent; anchors.margins: 6; spacing: 6
                                    Column { width: 216
                                        RoLabel { width: parent.width; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight; text: modelData.name; color: theme.ink; font.pixelSize: 12; font.bold: true }
                                        RoLabel { width: parent.width; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight; text: modelData.job; color: theme.muted; font.pixelSize: 10 }
                                    }
                                    Item {
                                        width: 166; height: parent.height
                                        RoDropDown {
                                            id: rankField
                                            anchors.fill: parent
                                            visible: parent.parent.parent.rankEditable
                                            label: modelData.rank; labelSize: 12
                                            labelColor: modelData.rankPending ? theme.focus : theme.ink
                                            hovered: rankHit.containsMouse; pressed: rankHit.pressed
                                        }
                                        RoLabel {
                                            visible: !parent.parent.parent.rankEditable
                                            width: parent.width; text: modelData.rank; elide: Text.ElideRight
                                            color: modelData.rankPending ? theme.focus : theme.ink
                                        }
                                    }
                                    RoLabel { width: 44; text: modelData.level; color: theme.ink; font.pixelSize: 12 }
                                    RoLabel { width: 72; text: modelData.online ? "Online" : "Offline"; color: modelData.online ? theme.online : theme.muted; font.pixelSize: 12 }
                                    RoLabel { width: Math.max(0, parent.width - 528); fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight; text: modelData.exp; color: theme.ink; font.pixelSize: 12 }
                                }
                                MouseArea { anchors.fill: parent; onClicked: panel.selectedCharacter = modelData.character }
                                MouseArea {
                                    id: rankHit
                                    hoverEnabled: true
                                    objectName: "guildMemberRank" + modelData.character
                                    x: 228; width: 166; height: parent.height
                                    enabled: parent.rankEditable
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        panel.selectedCharacter = modelData.character
                                        const point = rankField.mapToItem(panel, 0, rankField.height)
                                        uiState.guildAction("openMemberRank", {character: modelData.character, x: Math.round(point.x), y: Math.round(point.y), width: rankField.width, height: rankField.height})
                                    }
                                }
                            }
                        }
                    }
                    GuildButton {
                        objectName: "guildApplyRanks"
                        visible: !!panel.guildData.canChangeMemberRank
                        width: 150
                        label: panel.guildData.rankTransferTarget ? "Transfer leadership" : "Apply rank changes"
                        enabled: !!panel.guildData.canApplyMemberRanks
                        onClicked: uiState.guildAction("applyMemberRanks",
                            {transferTarget: panel.guildData.rankTransferTarget || 0})
                    }
                    GuildButton {
                        objectName: "guildExpelButton"
                        label: "Expel member"
                        visible: panel.canExpel
                        enabled: !!panel.selectedMember && panel.selectedMember.name !== panel.guildData.master
                        onClicked: {
                            panel.expelTarget = panel.selectedMember
                            panel.expelGuildId = panel.guildData.guildId
                            departureReason.text = ""
                            panel.confirmation = "expel"
                        }
                    }
                    RoLabel { visible: !(panel.guildData.members || []).length; text: "No member list received yet. Use Refresh to request it."; color: theme.muted }
                }
                Column {
                    visible: panel.guildData.tab === 2; width: parent.width; spacing: 4
                    RoLabel { text: "Positions and experience tax"; color: theme.ink; font.bold: true; font.pixelSize: 14; height: 24 }
                    // The server publishes the full list even for a single rank change.
                    // Keep the editors and their selections when another row updates.
                    Repeater {
                        model: panel.guildData.tab === 2 ? (panel.guildData.positions || []).length : 0
                        Rectangle {
                            id: positionRow
                            required property int index
                            readonly property var entry: (panel.guildData.positions || [])[index] || ({})
                            readonly property string savedName: entry.name || ""
                            readonly property int savedTax: entry.tax || 0
                            readonly property bool savedInvite: !!entry.invite
                            readonly property bool savedExpel: !!entry.expel
                            property bool invite: savedInvite
                            property bool expel: savedExpel
                            width: content.width; height: 38; color: theme.rowAlt; radius: 4
                            Row { x: 6; y: 6; spacing: 8
                                RoLabel { width: 26; text: "#" + positionRow.entry.id; color: theme.muted; anchors.verticalCenter: parent.verticalCenter }
                                RoField {
                                    width: 190; height: 26
                                    editing: rankName.activeFocus && !rankName.readOnly
                                    PositionEditor {
                                        id: rankName
                                        objectName: "rankName_" + positionRow.entry.id
                                        text: positionRow.savedName
                                        maximumLength: 23
                                    }
                                }
                                RoCheckBox { width:94; height:26; label:"Invite"; checked:positionRow.invite; enabled: !!panel.guildData.isMaster && !!(panel.guildData.menuFlags & 0x02)
                                    MouseArea { anchors.fill:parent; onClicked: positionRow.invite=!positionRow.invite }
                                }
                                RoCheckBox { width:94; height:26; label:"Expel"; checked:positionRow.expel; enabled: !!panel.guildData.isMaster && !!(panel.guildData.menuFlags & 0x02)
                                    MouseArea { anchors.fill:parent; onClicked: positionRow.expel=!positionRow.expel }
                                }
                                RoField {
                                    width: 42; height: 26
                                    editing: rankTax.activeFocus && !rankTax.readOnly
                                    PositionEditor {
                                        id: rankTax
                                        objectName: "rankTax_" + positionRow.entry.id
                                        text: positionRow.savedTax
                                        validator: IntValidator { bottom: 0; top: 50 }
                                    }
                                }
                                RoLabel { text: "%"; color: theme.muted; anchors.verticalCenter: parent.verticalCenter }
                                GuildButton { width: 64; label: "Save"; visible: !!panel.guildData.isMaster && !!(panel.guildData.menuFlags & 0x02); onClicked: uiState.guildAction("position", {id: positionRow.entry.id, name: rankName.text, invite: positionRow.invite, expel: positionRow.expel, tax: Number(rankTax.text)}) }
                            }
                        }
                    }
                }
                Column {
                    visible: panel.guildData.tab === 3; width: parent.width; spacing: 5
                    RoLabel { text: "Guild skill points: " + (panel.guildData.skillPoints || 0); color: theme.ink; font.bold: true; font.pixelSize: 14; height: 26 }
                    Repeater { model: panel.guildData.tab === 3 ? panel.guildData.skills || [] : []
                        Rectangle { required property var modelData; width: content.width; height: 42; color: theme.rowAlt; radius: 4
                            RoLabel { x: 10; width: Math.max(0, parent.width - 198); anchors.verticalCenter: parent.verticalCenter; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight; text: modelData.name; color: theme.ink; font.pixelSize: 13 }
                            RoLabel { x: parent.width - 178; anchors.verticalCenter: parent.verticalCenter; text: "Level " + modelData.level; color: theme.muted }
                            GuildButton { x: parent.width - width - 8; y: 8; label: "Level up"; visible: !!panel.guildData.isMaster && !!(panel.guildData.menuFlags & 0x04); enabled: !!modelData.upgrade && panel.guildData.skillPoints > 0; onClicked: uiState.guildAction("skill", {id: modelData.id}) }
                        }
                    }
                    RoLabel { visible: !(panel.guildData.skills || []).length; text: "No guild skills received yet."; color: theme.muted }
                }
                Column {
                    visible: panel.guildData.tab === 4; width: parent.width; spacing: 6
                    RoLabel { text: "Alliances and opposition"; font.bold: true; color: theme.ink; font.pixelSize: 14; height: 26 }
                    Repeater { model: panel.guildData.tab === 4 ? panel.guildData.relations || [] : []
                        Row {
                            id: relationRow
                            required property var modelData
                            width: parent.width
                            height: 28
                            spacing: 8
                            RoLabel {
                                height: parent.height; verticalAlignment: Text.AlignVCenter
                                width: parent.width - 90
                                text: (relationRow.modelData.hostile ? "Opposition   ·   " : "Ally   ·   ") + relationRow.modelData.name
                                color: relationRow.modelData.hostile ? theme.warning : theme.ink
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            GuildButton {
                                width: 80
                                label: "Remove"
                                visible: !!panel.guildData.isMaster
                                onClicked: uiState.guildAction("removeRelation", {
                                    guildId: relationRow.modelData.guildId,
                                    id: relationRow.modelData.id, hostile: relationRow.modelData.hostile
                                })
                            }
                        }
                    }
                    RoLabel { visible: !(panel.guildData.relations || []).length; text: "No alliances or hostile guilds."; color: theme.muted }
                }
                Column {
                    visible: panel.guildData.tab === 5; width: parent.width; spacing: 6
                    RoLabel { text: "Expulsion history"; font.bold: true; color: theme.ink; font.pixelSize: 14; height: 26 }
                    Repeater { model: panel.guildData.tab === 5 ? panel.guildData.bans || [] : []
                        RoLabel { required property var modelData; text: modelData.name + "   ·   " + modelData.reason; color: theme.ink; wrapMode: Text.Wrap; width: content.width; font.pixelSize: 12 }
                    }
                    RoLabel { visible: !(panel.guildData.bans || []).length; text: "No expelled members."; color: theme.muted }
                }
            }
        }
    }
    RoLabel { x: 14; y: parent.height - 40; height: 36; width: parent.width - 240; wrapMode: Text.Wrap; maximumLineCount: 2; verticalAlignment: Text.AlignVCenter; text: panel.feedback; color: theme.muted; font.pixelSize: 11; elide: Text.ElideRight }
    property var expelGuildId: 0
    property var disbandGuildId: 0
    property string disbandGuildName: ""
    property var leaveGuildId: 0
    GuildButton {
        objectName: "guildLeaveButton"
        x: parent.width - 214; y: parent.height - 36
        label: "Leave guild"
        visible: !!panel.guildData.joined && !panel.guildData.isMaster
        onClicked: {
            panel.leaveGuildId = panel.guildData.guildId
            panel.feedback = ""
            departureReason.text = "Leaving the guild"
            panel.confirmation = "leave"
        }
    }
    GuildButton { x: parent.width - 108; y: parent.height - 36; label: "Refresh"; onClicked: uiState.guildAction("refresh", {}) }
    GuildButton {
        objectName: "guildDisbandButton"
        x: parent.width - 214; y: parent.height - 36
        label: "Disband guild"
        visible: !!panel.guildData.joined && !!panel.guildData.isMaster
        enabled: !!panel.guildData.name
        onClicked: {
            panel.disbandGuildId = panel.guildData.guildId
            panel.disbandGuildName = panel.guildData.name
            departureReason.text = ""
            panel.confirmation = "disband"
        }
    }
    Rectangle {
        visible: panel.confirmation !== ""; anchors.fill: parent; color: theme.confirmationScrim; radius: 7
        MouseArea { anchors.fill: parent }
        RoFrame { width: 360; height: 158; anchors.centerIn: parent; showTitle: false
            RoLabel { x: 18; y: 16; width: 324; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 11; elide: Text.ElideRight
                text: panel.confirmation === "disband" ? "Type the guild name to disband it"
                    : panel.confirmation === "expel" && panel.expelTarget ? "Expel " + panel.expelTarget.name + "?" : "Leave this guild?"
                color: theme.ink; font.pixelSize: 16; font.bold: true }
            RoField { x: 18; y: 52; width: 324; height: 28; editing: departureReason.activeFocus && !departureReason.readOnly
                TextInput { font.family: theme.fontFamily; selectionColor: theme.focus; selectedTextColor: theme.selectionText; id: departureReason; objectName: "guildDepartureReason"; clip: true; anchors.fill: parent; anchors.leftMargin: theme.textInset; anchors.rightMargin: theme.textInset; verticalAlignment: TextInput.AlignVCenter; maximumLength: 39; color: theme.ink; selectByMouse: true }
            }
            RoLabel {
                objectName: "guildDepartureError"
                x: 18; y: 86; width: 324
                visible: panel.departureFailed
                text: "Unable to send guild request."
                color: theme.ink; font.pixelSize: 11
            }
            GuildButton { objectName: "guildDepartureCancel"; x: 142; y: 110; label: "Cancel"; onClicked: panel.confirmation = "" }
            GuildButton {
                objectName: "guildDepartureConfirm"
                x: 248; y: 110
                label: panel.confirmation === "disband" ? "Disband" : panel.confirmation === "expel" ? "Expel" : "Leave"
                enabled: panel.confirmation === "disband" ? departureReason.text === panel.disbandGuildName
                    : panel.confirmation === "expel" ? panel.canExpel : true
                primary: true
                onClicked: {
                    var sent = false
                    if (panel.confirmation === "expel" && panel.expelTarget) {
                        sent = uiState.guildAction("expel", {confirmed: true, guildId: panel.expelGuildId,
                            account: panel.expelTarget.account, character: panel.expelTarget.character,
                            reason: departureReason.text})
                    } else if (panel.confirmation === "disband") {
                        sent = uiState.guildAction("disband", {confirmed: true, guildId: panel.disbandGuildId,
                            name: departureReason.text})
                    } else if (panel.confirmation === "leave") {
                        sent = uiState.guildAction("leave", {confirmed: true, guildId: panel.leaveGuildId,
                            reason: departureReason.text})
                        if (sent) panel.feedback = "Leave requested; waiting for the server."
                    }
                    if (!sent) {
                        panel.departureFailed = true
                        return
                    }
                    panel.confirmation = ""
                    panel.expelTarget = null
                }
            }
        }
    }
}
