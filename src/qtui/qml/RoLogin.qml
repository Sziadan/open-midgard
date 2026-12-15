import QtQuick 2.15

RoFrame {
    showTitle: false
    id: panel
    objectName: "loginPanel"
    property var info: ({})
    property var buttons: []
    property string accountId: ""
    property string passwordMask: ""
    property bool passwordFocused: false
    property bool rememberAccount: false
    property bool caretVisible: true
    readonly property var account: info.account || ({})
    readonly property var password: info.password || ({})
    readonly property var remember: info.remember || ({})
    RoTheme { id: theme }

    // A winged crystal over a twilight sky. Keep the compact layout's
    // shorter header clear of the account field on small displays.
    Item {
        x: 1; y: 1; width: parent.width - 2
        height: panel.info.compact ? 19 : 82
        clip: true
        Rectangle {
            width: parent.width; height: parent.height + theme.radius
            radius: theme.radius
            gradient: Gradient {
                GradientStop { position: 0; color: "#283e79" }
                GradientStop { position: 0.6; color: "#416fb3" }
                GradientStop { position: 1; color: "#92c7ee" }
            }
        }
        RoWingedCrystal {
            width: parent.width * 2; height: parent.height * 2
            starCount: 13
            visible: !panel.info.compact
        }
        RoLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            y: panel.info.compact ? 0 : 39
            height: panel.info.compact ? 18 : 37
            verticalAlignment: Text.AlignVCenter
            text: panel.info.title || "OpenMidgard"
            color: theme.titleText
            font.family: "Georgia"; font.pixelSize: panel.info.compact ? 14 : 27
            font.bold: true; font.letterSpacing: 0.7
            style: Text.Raised; styleColor: theme.titleTop
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: theme.glint }
    }

    Repeater {
        model: [
            { name: "loginAccount", rect: panel.account, label: "Account ID", value: panel.accountId, focused: !panel.passwordFocused },
            { name: "loginPassword", rect: panel.password, label: "Password", value: panel.passwordMask.replace(/\*/g, "\u2022"), focused: panel.passwordFocused }
        ]
        delegate: Item {
            required property var modelData
            x: modelData.rect.x || 0; y: modelData.rect.y || 0
            width: modelData.rect.width || 0; height: modelData.rect.height || 0
            objectName: modelData.name
            RoLabel {
                y: -18; width: parent.width
                text: modelData.label
                color: theme.muted
                font.family: theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
            }
            RoField { anchors.fill: parent; editing: modelData.focused; emphasize: true }
            RoLabel {
                anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                text: modelData.value + (modelData.focused && panel.caretVisible ? "|" : "")
                textFormat: Text.PlainText
                color: theme.ink
                font.family: theme.fontFamily; font.pixelSize: 13
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideLeft
            }
        }
    }

    RoCheckBox {
        objectName: "loginRemember"
        x: panel.remember.x || 0; y: panel.remember.y || 0
        width: panel.remember.width || 0; height: panel.remember.height || 0
        checked: panel.rememberAccount
        label: panel.info.saveLabel || "Remember account ID"
    }

    Rectangle {
        x: panel.account.x || 0; y: panel.info.compact ? 194 : 296
        width: panel.account.width || 0; height: 1
        color: theme.divider
    }
    RoDropDown {
        objectName: "loginProviderButton"
        readonly property var bounds: panel.info.provider || ({})
        x: bounds.x || 0; y: bounds.y || 0
        width: bounds.width || 0; height: bounds.height || 0
        visible: width > 0
        label: panel.info.providerLabel || ""
        open: !!panel.info.providerCombo
        labelSize: 11
    }
    Repeater {
        model: panel.buttons
        delegate: RoTextButton {
            id: action
            required property var modelData
            objectName: "loginButton" + modelData.id
            x: modelData.x - panel.x; y: modelData.y - panel.y
            width: modelData.width; height: modelData.height
            label: modelData.label || ""
            labelSize: modelData.id === 120 ? 13 : 11
            labelBold: modelData.id === 120
            primary: modelData.id === 120
            hovered: hoverArea.containsMouse
            MouseArea { id: hoverArea; anchors.fill: parent; acceptedButtons: Qt.NoButton; hoverEnabled: true }
        }
    }
}
