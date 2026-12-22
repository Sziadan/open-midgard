import QtQuick

RoFrame {
    id: panel
    required property var editor
    required property int hoveredAction
    required property int pressedAction
    required property bool smoothPreview
    showTitle: false
    RoTheme { id: theme }
    RoCharacterHeader { title: "Stylist" }
    RoCharacterSky {
        x: 12; y: 44; width: 170; height: 245; clip: true
        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Math.round(parent.height - parent.groundY - height / 8)
            height: 264; width: 220
            cache: false
            smooth: panel.smoothPreview
            source: panel.editor.revision ? "image://openmidgard/stylistpreview?rev=" + panel.editor.revision : ""
        }
    }
    Rectangle {
        x: 194; y: 296; width: 226; height: 31
        color: theme.rowAlt; radius: 6
        RoLabel {
            anchors.centerIn: parent
            text: panel.editor.selection || ""
            color: theme.focus; font.bold: true
        }
    }
    RoLabel {
        x: 456; y: 299; width: 46; height: 26
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        text: panel.editor.page || ""; role: "caption"
    }
    Rectangle { x: 12; y: 332; width: parent.width - 24; height: 1; color: theme.bodyBorder }
    Repeater {
        id: actions
        readonly property var entries: panel.editor.controls || []
        model: entries.length
        delegate: RoTextButton {
            required property int index
            readonly property var entry: actions.entries[index] || ({})
            readonly property bool tile: entry.action >= 100
            readonly property bool applyButton: entry.action === 2
            x: entry.rect?.x ?? 0; y: entry.rect?.y ?? 0
            width: entry.rect?.width ?? 0; height: entry.rect?.height ?? 0
            enabled: entry.action === 1 || (!panel.editor.waiting && (!applyButton || !!panel.editor.changed))
            hovered: panel.hoveredAction === entry.action
            pressed: panel.pressedAction === entry.action
            primary: !!entry.active && enabled
            label: tile ? "" : applyButton && panel.editor.waiting ? "Applying…" : entry.label || ""
            Image {
                visible: parent.tile && !!parent.entry.thumbnail
                anchors.horizontalCenter: parent.horizontalCenter
                y: 3; width: 52; height: 42
                source: visible ? parent.entry.sample || "" : ""
                smooth: panel.smoothPreview
                fillMode: Image.PreserveAspectFit
            }
            Rectangle {
                visible: parent.tile && !parent.entry.thumbnail
                anchors.horizontalCenter: parent.horizontalCenter
                y: 7; width: 37; height: 34; radius: 10
                color: visible ? parent.entry.sample || "transparent" : "transparent"
                border.color: "#4420345c"
                Rectangle {
                    x: 3; y: 2; width: parent.width-6; height: 10; radius: 6
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#77ffffff" }
                        GradientStop { position: 1; color: "transparent" }
                    }
                }
            }
            RoLabel {
                visible: parent.tile
                anchors.horizontalCenter: parent.horizontalCenter
                y: 45; font.pixelSize: 11; font.bold: parent.primary
                color: parent.primary ? "white" : theme.ink
                text: visible ? parent.entry.label || "" : ""
            }
        }
    }
}
