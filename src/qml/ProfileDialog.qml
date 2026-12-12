import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "profileDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    title: qsTr("Backup Profiles")
    Material.roundedScale: theme.radius
    standardButtons: Dialog.Close

    property bool showAddForm: false

    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        border.width: 1
        radius: Math.min(10, Math.max(4, theme.radius))
    }
    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.light ? 0.32 : 0.62)
    }

    Connections {
        target: backend
        function onProfileConfigPicked(path) {
            configField.text = path
        }
    }

    onOpened: {
        showAddForm = false
        nameField.text = ""
        configField.text = ""
        systemCheck.checked = false
    }

    ColumnLayout {
        implicitWidth: 480
        spacing: 14
        LayoutMirroring.enabled: translator.isRtl
        LayoutMirroring.childrenInherit: true

        Label {
            Layout.fillWidth: true
            text: qsTr("Switch between auto-discovered system repositories and user Kopia profiles.")
            font.pixelSize: theme.textSize
            color: theme.colors.muted || theme.foreground
            wrapMode: Text.Wrap
        }

        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(220, Math.max(76, count * 64))
            clip: true
            spacing: 6
            model: backend.profileModel

            delegate: Rectangle {
                id: profRow
                required property string id
                required property string name
                required property string mode
                required property string configPath
                required property bool isActive

                width: ListView.view.width
                height: 58
                radius: Math.min(6, Math.max(4, theme.radius))
                color: isActive ? Qt.alpha(theme.accent, 0.14) : (theme.colors.lighter_background || theme.background)
                border.color: isActive ? theme.accent : Qt.alpha(theme.colors.selection, 0.6)
                border.width: 1

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        backend.switchProfile(profRow.id)
                        dlg.close()
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 10

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        RowLayout {
                            spacing: 8
                            Label {
                                text: profRow.name
                                font.bold: true
                                font.pixelSize: theme.textSize
                                color: theme.foreground
                            }
                            Rectangle {
                                implicitWidth: modeLbl.implicitWidth + 10
                                implicitHeight: 18
                                radius: 4
                                color: Qt.alpha(theme.colors.selection, 0.55)
                                Label {
                                    id: modeLbl
                                    anchors.centerIn: parent
                                    text: profRow.mode === "system" ? qsTr("System") : qsTr("User")
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: theme.foreground
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            LayoutMirroring.enabled: false
                            horizontalAlignment: Text.AlignLeft
                            text: profRow.configPath
                            font.family: "monospace"
                            font.pixelSize: Math.max(10, theme.textSize - 1)
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideMiddle
                        }
                    }

                    Label {
                        visible: profRow.isActive
                        text: qsTr("Active")
                        font.bold: true
                        font.pixelSize: Math.max(10, theme.textSize - 1)
                        color: theme.accent
                    }
                }
            }
        }

        Button {
            visible: !dlg.showAddForm
            Layout.alignment: Qt.AlignLeft
            text: qsTr("+ Add Custom Profile")
            flat: true
            focusPolicy: Qt.NoFocus
            onClicked: {
                dlg.showAddForm = true
                nameField.forceActiveFocus()
            }
        }

        Rectangle {
            visible: dlg.showAddForm
            Layout.fillWidth: true
            implicitHeight: addFormCol.implicitHeight + 24
            radius: Math.min(8, Math.max(4, theme.radius))
            color: theme.colors.lighter_background || theme.background
            border.color: Qt.alpha(theme.colors.selection, 0.65)

            ColumnLayout {
                id: addFormCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                Label {
                    text: qsTr("Add Custom Repository Profile")
                    font.bold: true
                    color: theme.foreground
                }

                TextField {
                    id: nameField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Profile name (e.g. Offsite S3)")
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: configField
                        Layout.fillWidth: true
                        LayoutMirroring.enabled: false
                        horizontalAlignment: Text.AlignLeft
                        placeholderText: "/home/user/.config/kopia/repository.config"
                    }

                    Button {
                        text: qsTr("Browse…")
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.pickProfileConfigFile()
                    }
                }

                CheckBox {
                    id: systemCheck
                    text: qsTr("Requires elevated system helper (root-owned repo)")
                }

                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Button {
                        text: qsTr("Cancel")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        onClicked: dlg.showAddForm = false
                    }
                    Button {
                        id: saveProfileBtn
                        text: qsTr("Save Profile")
                        highlighted: true
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: theme.radius
                        enabled: nameField.text.trim().length > 0 && configField.text.trim().length > 0
                        onClicked: {
                            backend.addCustomProfile(nameField.text, configField.text, systemCheck.checked)
                            dlg.showAddForm = false
                        }
                        contentItem: Label {
                            text: saveProfileBtn.text
                            font: saveProfileBtn.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }
    }
}
