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
        model: 2
        delegate: Item {
            id: loginField
            required property int index
            readonly property bool password: index === 1
            readonly property var bounds: password ? panel.password : panel.account
            x: bounds.x || 0; y: bounds.y || 0
            width: bounds.width || 0; height: bounds.height || 0
            objectName: password ? "loginPassword" : "loginAccount"
            RoLabel {
                y: -18; width: parent.width
                text: loginField.password ? "Password" : "Account ID"
                color: theme.muted
                font.family: theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
            }
            RoField {
                anchors.fill: parent
                editing: loginField.password === panel.passwordFocused
                emphasize: true
                RoFieldText {
                    x: 10
                    caretName: loginField.password ? "loginPasswordCaret" : "loginAccountCaret"
                    caretIndex: (loginField.password ? panel.info.passwordCursor : panel.info.accountCursor) ?? text.length
                    text: loginField.password ? panel.passwordMask.replace(/\*/g, "\u2022") : panel.accountId
                    font.pixelSize: 13
                    showCaret: parent.editing && panel.caretVisible
                }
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
