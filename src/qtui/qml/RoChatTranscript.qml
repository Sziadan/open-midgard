import QtQuick

// Native chat owns pointer capture, scrolling and double clicks. Use the
// rendered rows' own font metrics to hit-test the drag in scene coordinates.
Item {
    id: transcript
    RoTheme { id: theme }
    required property var entries
    required property string rowPrefix
    required property int fontPixelSize
    readonly property int pitch: 14
    property int anchorRow: -1
    property int anchorColumn: 0
    property int endRow: -1
    property string selection: ""
    property var originalRows: []
    clip: true

    function resetSelection() {
        if (anchorRow < 0) return
        for (let i = 0; i < chatRows.count; ++i) {
            const row = chatRows.itemAt(i)
            if (row) row.deselect()
        }
        anchorRow = endRow = -1
        selection = ""
        originalRows = []
    }
    onVisibleChanged: if (!visible) resetSelection()
    onEntriesChanged: {
        // Appending below the selection is safe. Scrolling or replacing
        // selected lines must never copy different text from the highlight.
        if (anchorRow < 0) return
        for (let i = Math.min(anchorRow, endRow); i <= Math.max(anchorRow, endRow); ++i) {
            if (!entries[i] || entries[i].text !== originalRows[i].text) {
                resetSelection()
                break
            }
        }
        if (anchorRow >= 0) originalRows = entries
    }
    function beginSelection(sx, sy) {
        const p = mapFromItem(null, sx, sy)
        if (!visible || !contains(p)) return false
        const index = Math.max(0, Math.floor((p.y - 3) / pitch))
        const row = chatRows.itemAt(index)
        if (!row) return false
        originalRows = entries
        anchorRow = endRow = index
        anchorColumn = row.positionAt(p.x - row.x, 0)
        return true
    }
    function extendSelection(sx, sy) {
        if (anchorRow < 0 || !chatRows.count) return
        const p = mapFromItem(null, sx, sy)
        const index = Math.max(0, Math.min(chatRows.count - 1, Math.floor((p.y - 3) / pitch)))
        const row = chatRows.itemAt(index)
        if (!row) return
        const column = p.y < 0 ? 0 : p.y >= 3 + chatRows.count * pitch ? row.length
            : row.positionAt(p.x - row.x, 0)
        const forward = index > anchorRow || (index === anchorRow && column >= anchorColumn)
        const first = Math.min(anchorRow, index), last = Math.max(anchorRow, index)
        const lines = []
        for (let i = Math.min(first, endRow); i <= Math.max(last, endRow); ++i) {
            const item = chatRows.itemAt(i)
            if (i < first || i > last) {
                item.deselect()
                continue
            }
            const start = i === first ? (forward ? anchorColumn : column) : 0
            const stop = i === last ? (forward ? column : anchorColumn) : item.length
            item.select(start, stop)
            lines.push(item.selectedText)
        }
        endRow = index
        selection = lines.join("\n")
    }

    RoRowRepeater {
        id: chatRows
        sourceRows: transcript.entries
        delegate: TextEdit {
            required property int rowIndex
            readonly property var entry: chatRows.rows[rowIndex] || ({})
            objectName: transcript.rowPrefix + rowIndex
            x: theme.textInset; y: rowIndex * transcript.pitch + 3
            width: Math.max(0, transcript.width - 2 * x); height: 18
            text: entry.text || ""; color: entry.color || theme.ink
            font.family: theme.fontFamily; font.pixelSize: transcript.fontPixelSize
            textFormat: TextEdit.PlainText; wrapMode: TextEdit.NoWrap; clip: true
            readOnly: true; activeFocusOnPress: false; selectByMouse: false
            persistentSelection: true
            selectionColor: theme.focus; selectedTextColor: theme.selectionText
        }
    }
}
