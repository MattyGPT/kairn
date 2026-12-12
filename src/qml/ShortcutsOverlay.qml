import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: help
    objectName: "help"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        border.width: 1
        radius: Math.min(10, Math.max(4, theme.radius))
    }
    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.light ? 0.32 : 0.62)
    }

    ColumnLayout {
        implicitWidth: 460
        spacing: 14
        LayoutMirroring.enabled: translator.isRtl
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: qsTr("Keyboard Shortcuts")
                font.pixelSize: theme.textSize + 5
                font.bold: true
                color: theme.foreground
            }
            Label {
                text: "Esc"
                font.pixelSize: Math.max(10, theme.textSize - 1)
                color: theme.colors.muted || theme.foreground
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Qt.alpha(theme.colors.selection, 0.5)
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 20
            rowSpacing: 8

            Repeater {
                model: [
                    { keys: "1 – 5", action: qsTr("Switch primary views") },
                    { keys: "B / Space", action: qsTr("Start backup (Overview)") },
                    { keys: "U", action: qsTr("Unlock or lock repository") },
                    { keys: "R", action: qsTr("Refresh status & snapshots") },
                    { keys: "/", action: qsTr("Focus search / filter") },
                    { keys: "V", action: qsTr("Toggle file version history") },
                    { keys: "Ctrl+Shift+R", action: qsTr("Open Safe Restore Wizard") },
                    { keys: "Ctrl+P", action: qsTr("Open Profile Switcher") },
                    { keys: "? / F1", action: qsTr("Show or hide shortcuts") },
                    { keys: "Esc", action: qsTr("Close dialog / safe cancel") },
                    { keys: "Q / Ctrl+Q", action: qsTr("Quit Kairn") }
                ]

                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 10

                    Rectangle {
                        Layout.preferredWidth: 88
                        Layout.preferredHeight: 24
                        radius: 4
                        color: Qt.alpha(theme.colors.selection, 0.45)

                        Label {
                            anchors.centerIn: parent
                            text: modelData.keys
                            font.family: "monospace"
                            font.pixelSize: Math.max(10, theme.textSize - 1)
                            font.bold: true
                            color: theme.accent
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: modelData.action
                        font.pixelSize: theme.textSize
                        color: theme.foreground
                        elide: Text.ElideRight
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 4
            text: qsTr("Single-key shortcuts pause automatically while typing in text fields.")
            font.pixelSize: Math.max(10, theme.textSize - 1)
            color: theme.colors.muted || theme.foreground
            wrapMode: Text.Wrap
        }
    }
}
