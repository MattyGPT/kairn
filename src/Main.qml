import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1120
    height: 740
    minimumWidth: 820
    minimumHeight: 560
    visible: true
    title: "Kairn"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: translator.isRtl

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "U"; onActivated: backend.toggleUnlock() }
    Shortcut { sequence: "R"; onActivated: backend.refresh() }
    Shortcut { sequence: "Q"; onActivated: Qt.quit() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 16

            Label {
                objectName: "headline"
                Layout.alignment: Qt.AlignHCenter
                text: backend.statusHeadline
                font.pixelSize: 28
                font.bold: true
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Kopia Backup & Restore Manager")
                color: theme.colors.muted || theme.foreground
                font.pixelSize: theme.textSize + 2
            }

            Button {
                id: unlockButton
                objectName: "unlockButton"
                Layout.alignment: Qt.AlignHCenter
                text: backend.unlocked ? qsTr("Lock") : qsTr("Unlock")
                highlighted: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.toggleUnlock()
                contentItem: Label {
                    text: unlockButton.text
                    font: unlockButton.font
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "U", action: qsTr("Unlock") },
                    { keys: "R", action: qsTr("Refresh") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 64
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
