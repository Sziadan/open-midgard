import QtQuick

Item {
    id: window
    objectName: "questJournalWindow"
    required property var journal
    readonly property int footerTop: journal.footer || 0
    readonly property int objectivesTop: journal.objectivesTop || 0
    visible: journal.title !== undefined
    x: journal.x || 0
    y: journal.y || 0
    width: journal.width || 0
    height: journal.height || 0
    z: journal.layer || 0
    RoTheme { id: theme }
    RoFrame { anchors.fill: parent; titleLabel: journalTitle }
    RoWindowTitle { id: journalTitle; x: 8; rightInset: 40; text: "Quest Journal" }
    RoChromeButton { x: parent.width-36; y: 1; width: 18; height: 16; label: window.journal.collapsed ? "B" : "_"; titleControl: true }
    RoChromeButton { x: parent.width-18; y: 1; width: 18; height: 16; label: "X"; titleControl: true }
    Rectangle {
        y: theme.titleHeight
        width: 205
        height: Math.max(0, parent.height - y)
        color: theme.fieldFill

        Row {
            Repeater {
                model: ["Active", "Inactive", "All"]
                delegate: RoTabButton {
                    required property int index
                    required property string modelData
                    width: 68; height: 34 - theme.titleHeight
                    selected: window.journal.tab === index; label: modelData; labelSize: 11
                }
            }
        }

        Column {
            x: 4
            y: 34 - theme.titleHeight
            width: parent.width - 8
            Repeater {
                model: window.journal.rows || []
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    height: 22
                    color: modelData.selected ? theme.rowSelected : "transparent"
                    RoLabel {
                        x: 5
                        width: parent.width - 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.title + (modelData.active ? "" : " (Inactive)")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.pixelSize: 12
                    }
                }
            }
        }
        RoTextButton { x: 8; y: window.footerTop - parent.y; width: 90; height: 26; label: "Previous"; visible: !!window.journal.previous; labelSize: 11 }
        RoTextButton { x: 110; y: window.footerTop - parent.y; width: 90; height: 26; label: "Next"; visible: !!window.journal.next; labelSize: 11 }
    }

    RoLabel {
        x: 219; y: 24; width: parent.width - x - 8
        text: window.journal.title || ""
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.pixelSize: 14
        font.bold: true
    }
    RoLabel {
        x: 219; y: 47; width: parent.width - x - 8
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10; elide: Text.ElideRight
        text: window.journal.expiry || ""
        textFormat: Text.PlainText
        font.pixelSize: 12
    }
    RoLabel {
        x: 219; y: 72; width: parent.width - x - 10; height: Math.max(0, window.objectivesTop - y - 5)
        text: window.journal.description || ""
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignTop
        elide: Text.ElideRight
        font.pixelSize: 12
    }
    Column {
        x: 219; y: window.objectivesTop; width: parent.width - x - 8
        Repeater {
            model: window.journal.objectives || []
            delegate: RoLabel {
                required property string modelData
                width: parent.width
                height: 20
                text: modelData
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: 12
            }
        }
    }
    RoTextButton {
        x: 219; y: window.footerTop; width: 100; height: 26
        visible: !!window.journal.action; label: window.journal.action || ""; labelSize: 11
    }
    RoResizeGrip { anchors.right: parent.right; anchors.bottom: parent.bottom; visible: !window.journal.collapsed }
}
