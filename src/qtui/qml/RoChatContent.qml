import QtQuick

Item {
    id: chat
    RoTheme { id: theme }
    property int fontPixelSize: 13
    property color historyColor: theme.transcript
    property var sourceRects: ({})
    property bool expanded: true

    Rectangle {
        visible: chat.expanded
        x: 1; y: pane.y; width: parent.width - 2; height: pane.height
        color: chat.historyColor
    }
    Rectangle {
        id: pane
        objectName: "chatHistoryPane"
        readonly property var bounds: chat.sourceRects.history || ({})
        x: bounds.x || 0; y: bounds.y || 0
        width: bounds.width || 0; height: bounds.height || 0
        visible: chat.expanded
        color: "transparent"; clip: true
        Item {
            id: transcript
            objectName: "chatTranscript"
            anchors.fill: parent
            anchors.rightMargin: (uiState.chatWindowScrollBar.visible || false) ? 13 : 0
            clip: true
            Repeater {
                id: chatLineRepeater
                readonly property var entries: uiState.chatWindowLines || []
                model: entries.length
                delegate: RoLabel {
                    readonly property var modelData: chatLineRepeater.entries[index] || ({})
                    required property int index
                    objectName: "sourceChatRow" + index
                    x: theme.textInset; y: index * 14 + 3
                    width: Math.max(0, transcript.width - 2 * x); height: 18
                    text: modelData.text; textFormat: Text.PlainText
                    color: modelData.color
                    font.family: theme.fontFamily; font.pixelSize: chat.fontPixelSize
                    wrapMode: Text.NoWrap; clip: true
                }
            }
        }
    }
    RoSourceScrollBar {
        trackBounds: chat.sourceRects.scrollTrack || ({})
        thumbBounds: chat.sourceRects.scrollThumb || ({})
        upBounds: chat.sourceRects.scrollUp || ({})
        downBounds: chat.sourceRects.scrollDown || ({})
        arrowPrefix: "chatScrollArrow"
        shown: chat.expanded && (uiState.chatWindowScrollBar.visible || false)
    }

    component ChatInput: RoField {
        id: field
        property int fieldId: 2
        property string sourceText: ""
        property bool inputActive: false
        property alias editor: edit
        height: 30
        emphasize: true
        editing: inputActive
        TextInput {
            id: edit
            objectName: field.fieldId === 1 ? "chatWhisperEditor" : "chatMessageEditor"
            anchors.fill: parent
            anchors.leftMargin: theme.textInset
            anchors.rightMargin: theme.textInset
            verticalAlignment: TextInput.AlignVCenter
            color: field.fieldId !== 2 ? theme.ink
                : (uiState.chatWindowUi.talkType === 1 ? "#800080"
                : uiState.chatWindowUi.talkType === 2 ? "#008080" : theme.ink)
            font.family: theme.fontFamily
            font.pixelSize: chat.fontPixelSize
            selectionColor: theme.focus
            selectedTextColor: theme.selectionText
            selectByMouse: true
            persistentSelection: true
            clip: true
            maximumLength: field.fieldId === 1 ? 24 : 180
            onActiveFocusChanged: if (activeFocus) uiState.focusChat(field.fieldId)
            onTextEdited: {
                const accepted = uiState.editChat(field.fieldId, text)
                if (accepted !== text) text = accepted
            }
            Keys.onReturnPressed: { if (!inputMethodComposing) uiState.chatKey(13) }
            Keys.onEnterPressed: { if (!inputMethodComposing) uiState.chatKey(13) }
            Keys.onEscapePressed: uiState.chatKey(27)
            Keys.onTabPressed: uiState.chatKey(9)
            Keys.onBacktabPressed: uiState.chatKey(9)
            Keys.onUpPressed: { if (!inputMethodComposing) uiState.chatKey(38) }
            Keys.onDownPressed: { if (!inputMethodComposing) uiState.chatKey(40) }
        }
        RoLabel {
            anchors.left: parent.left
            anchors.leftMargin: theme.textInset
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 2 * theme.textInset
            elide: Text.ElideRight
            text: field.fieldId === 1 ? "Whisper to" : uiState.chatWindowWhisperTargetText.length > 0
                ? "Whisper…" : uiState.chatWindowUi.talkType === 1 ? "Party message…"
                : uiState.chatWindowUi.talkType === 2 ? "Guild message…" : "Message…"
            color: theme.muted
            visible: edit.text.length === 0 && !edit.activeFocus && !edit.inputMethodComposing
            font.family: theme.fontFamily
            font.pixelSize: Math.min(13, chat.fontPixelSize)
        }
        onSourceTextChanged: if (edit.text !== sourceText) edit.text = sourceText
        onInputActiveChanged: {
            if (inputActive) edit.forceActiveFocus()
            else edit.focus = false
        }
        Component.onCompleted: { edit.text = sourceText; if (inputActive) edit.forceActiveFocus() }
    }
    ChatInput {
        id: whisper
        objectName: "chatWhisperField"
        x: chat.sourceRects.whisper ? chat.sourceRects.whisper.x : 0
        y: chat.sourceRects.whisper ? chat.sourceRects.whisper.y : parent.height - height
        width: chat.sourceRects.whisper ? chat.sourceRects.whisper.width : 126
        height: chat.sourceRects.whisper ? chat.sourceRects.whisper.height : 30
        fieldId: 1
        sourceText: uiState.chatWindowWhisperTargetText
        inputActive: uiState.chatWindowWhisperInputActive
    }
    ChatInput {
        id: message
        objectName: "chatMessageField"
        x: chat.sourceRects.message ? chat.sourceRects.message.x : 134
        y: chat.sourceRects.message ? chat.sourceRects.message.y : parent.height - height
        width: chat.sourceRects.message ? chat.sourceRects.message.width : parent.width - x
        height: chat.sourceRects.message ? chat.sourceRects.message.height : 30
        sourceText: uiState.chatWindowInputText
        inputActive: uiState.chatWindowMessageInputActive
    }
    Repeater {
        model: 2
        delegate: RoDropDown {
            readonly property var modelData: (index === 0 ? chat.sourceRects.whisperComboButton
                                                         : chat.sourceRects.destinationComboButton) || ({})
            required property int index
            objectName: "sourceChatComboButton"+index
            x: modelData.x || 0; y: modelData.y || 0
            width: modelData.width || 0; height: modelData.height || 0
            visible: width > 0 && height > 0
            arrowOnly: true
            hovered: modelData.state === 1
            pressed: modelData.state === 2
        }
    }
}
