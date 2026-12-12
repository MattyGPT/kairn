import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: rail

    property int currentPage: 0
    property bool compact: false

    signal pageSelected(int index)
    signal profileSwitcherRequested()
    signal shortcutsRequested()

    color: theme.colors.lighter_background || theme.background

    // Subtle divider line on inner edge
    Rectangle {
        width: 1
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        color: Qt.alpha(theme.colors.selection, 0.55)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: rail.compact ? 8 : 12
        spacing: 8

        // App brand & Profile Switcher (Ctrl+P)
        Rectangle {
            id: profileCard
            objectName: "profileSwitcherButton"
            Layout.fillWidth: true
            Layout.preferredHeight: rail.compact ? 44 : 62
            radius: Math.min(8, Math.max(4, theme.radius))
            color: profileHover.hovered ? Qt.alpha(theme.colors.selection, 0.55) : Qt.alpha(theme.background, 0.55)
            border.color: Qt.alpha(theme.colors.selection, 0.65)
            border.width: 1

            HoverHandler { id: profileHover }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: rail.profileSwitcherRequested()
            }

            RowLayout {
                anchors.fill: parent
                anchors.margins: rail.compact ? 6 : 10
                spacing: 8

                Rectangle {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    Layout.alignment: Qt.AlignVCenter
                    radius: Math.min(6, Math.max(4, theme.radius))
                    color: theme.accent

                    Label {
                        anchors.centerIn: parent
                        text: "K"
                        font.bold: true
                        font.pixelSize: 14
                        color: theme.accentForeground
                    }
                }

                ColumnLayout {
                    visible: !rail.compact
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: backend.activeProfileName.length > 0 ? backend.activeProfileName : qsTr("No Profile")
                        font.pixelSize: theme.textSize
                        font.bold: true
                        color: theme.foreground
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        spacing: 6
                        Rectangle {
                            Layout.preferredWidth: 7
                            Layout.preferredHeight: 7
                            radius: 4
                            color: {
                                if (backend.heroState === "failed") return theme.colors.red || "#f7768e"
                                if (backend.heroState === "running") return theme.colors.blue || "#7aa2f7"
                                if (backend.heroState === "attention") return theme.colors.yellow || "#e0af68"
                                return backend.unlocked ? (theme.colors.green || "#9ece6a") : (theme.colors.muted || "#71717a")
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: backend.isSystemProfile ? qsTr("System · Ctrl+P") : qsTr("User · Ctrl+P")
                            font.pixelSize: Math.max(10, theme.textSize - 2)
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            ToolTip.delay: 450
            ToolTip.visible: rail.compact && profileHover.hovered
            ToolTip.text: (backend.activeProfileName || qsTr("Profiles")) + " (Ctrl+P)"
        }

        // Primary 5 Navigation Items
        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 4

            Repeater {
                model: [
                    { idx: 0, key: "1", icon: "◈", label: qsTr("Overview") },
                    { idx: 1, key: "2", icon: "◷", label: qsTr("Snapshots") },
                    { idx: 2, key: "3", icon: "◫", label: qsTr("Sources") },
                    { idx: 3, key: "4", icon: "◧", label: qsTr("Policies") },
                    { idx: 4, key: "5", icon: "◉", label: qsTr("Activity") }
                ]

                delegate: Rectangle {
                    id: navItem
                    required property var modelData
                    objectName: "navItem_" + modelData.idx
                    readonly property bool active: rail.currentPage === modelData.idx

                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    radius: Math.min(6, Math.max(4, theme.radius))
                    color: active ? Qt.alpha(theme.accent, theme.light ? 0.16 : 0.18)
                                  : (itemHover.hovered ? Qt.alpha(theme.colors.selection, 0.45) : "transparent")
                    border.color: active ? Qt.alpha(theme.accent, 0.45) : "transparent"
                    border.width: 1

                    HoverHandler { id: itemHover }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: rail.pageSelected(navItem.modelData.idx)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: rail.compact ? 0 : 10
                        anchors.rightMargin: rail.compact ? 0 : 10
                        spacing: 10

                        Label {
                            Layout.alignment: Qt.AlignVCenter | (rail.compact ? Qt.AlignHCenter : Qt.AlignLeft)
                            Layout.fillWidth: rail.compact
                            horizontalAlignment: Text.AlignHCenter
                            text: navItem.modelData.icon
                            font.pixelSize: 15
                            color: navItem.active ? theme.accent : (theme.colors.dark_foreground || theme.foreground)
                        }

                        Label {
                            visible: !rail.compact
                            Layout.fillWidth: true
                            text: navItem.modelData.label
                            font.pixelSize: theme.textSize
                            font.bold: navItem.active
                            color: navItem.active ? theme.foreground : (theme.colors.dark_foreground || theme.foreground)
                            elide: Text.ElideRight
                        }

                        Rectangle {
                            visible: !rail.compact
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            radius: 4
                            color: navItem.active
                                   ? Qt.alpha(theme.accent, theme.light ? 0.24 : 0.28)
                                   : Qt.alpha(theme.colors.selection, 0.55)
                            border.color: navItem.active ? Qt.alpha(theme.accent, 0.55) : "transparent"

                            Label {
                                anchors.centerIn: parent
                                text: navItem.modelData.key
                                font.pixelSize: 10
                                font.bold: true
                                color: navItem.active ? theme.foreground : (theme.colors.dark_foreground || theme.foreground)
                            }
                        }
                    }

                    ToolTip.delay: 450
                    ToolTip.visible: rail.compact && itemHover.hovered
                    ToolTip.text: navItem.modelData.label + " (" + navItem.modelData.key + ")"
                }
            }
        }

        Item { Layout.fillHeight: true }

        // Active background job pill (when running)
        Rectangle {
            visible: backend.jobActive
            objectName: "railJobPill"
            Layout.fillWidth: true
            Layout.preferredHeight: rail.compact ? 38 : 54
            radius: Math.min(8, Math.max(4, theme.radius))
            color: Qt.alpha(theme.colors.blue || "#7aa2f7", 0.16)
            border.color: Qt.alpha(theme.colors.blue || "#7aa2f7", 0.5)

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: rail.pageSelected(4)
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: rail.compact ? 6 : 8
                spacing: 4

                RowLayout {
                    spacing: 6
                    Label {
                        Layout.fillWidth: true
                        text: rail.compact ? Math.round(Math.max(0, backend.jobPercent) * 100) + "%" : backend.jobTitle
                        horizontalAlignment: rail.compact ? Text.AlignHCenter : Text.AlignLeft
                        font.pixelSize: Math.max(10, theme.textSize - 1)
                        font.bold: true
                        color: theme.colors.blue || "#7aa2f7"
                        elide: Text.ElideRight
                    }
                    Label {
                        visible: !rail.compact && backend.jobPercent >= 0
                        text: Math.round(backend.jobPercent * 100) + "%"
                        font.pixelSize: Math.max(10, theme.textSize - 1)
                        font.bold: true
                        color: theme.foreground
                    }
                }

                ProgressBar {
                    visible: !rail.compact
                    Layout.fillWidth: true
                    value: Math.max(0, backend.jobPercent)
                    indeterminate: backend.jobPercent < 0
                }
            }
        }

        // Lock / Unlock Pill (U)
        Rectangle {
            id: lockPill
            objectName: "railUnlockPill"
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            radius: Math.min(6, Math.max(4, theme.radius))
            color: backend.unlocked
                   ? Qt.alpha(theme.colors.green || "#9ece6a", 0.14)
                   : Qt.alpha(theme.accent, theme.light ? 0.18 : 0.22)
            border.color: backend.unlocked
                          ? Qt.alpha(theme.colors.green || "#9ece6a", 0.45)
                          : Qt.alpha(theme.accent, 0.55)

            HoverHandler { id: lockHover }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: backend.toggleUnlock()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: rail.compact ? 4 : 10
                anchors.rightMargin: rail.compact ? 4 : 10
                spacing: 8

                Label {
                    Layout.fillWidth: rail.compact
                    horizontalAlignment: Text.AlignHCenter
                    text: backend.unlocked ? "●" : "○"
                    font.pixelSize: 12
                    color: backend.unlocked ? (theme.colors.green || "#9ece6a") : theme.accent
                }

                Label {
                    visible: !rail.compact
                    Layout.fillWidth: true
                    text: backend.unlocking ? qsTr("Unlocking…")
                          : (backend.unlocked ? qsTr("Unlocked · Lock") : qsTr("Unlock (U)"))
                    font.pixelSize: Math.max(11, theme.textSize - 1)
                    font.bold: true
                    color: theme.foreground
                    elide: Text.ElideRight
                }
            }

            ToolTip.delay: 450
            ToolTip.visible: rail.compact && lockHover.hovered
            ToolTip.text: backend.unlocked ? qsTr("Lock repository (U)") : qsTr("Unlock repository (U)")
        }

        // Shortcuts trigger (?)
        Button {
            objectName: "shortcutsButton"
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            flat: true
            focusPolicy: Qt.NoFocus
            Material.roundedScale: theme.radius
            text: rail.compact ? "?" : qsTr("Shortcuts  ?")
            onClicked: rail.shortcutsRequested()
        }
    }
}
