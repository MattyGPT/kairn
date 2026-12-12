import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: page

    signal openActivityRequested(int runIndex)
    signal openSourcesRequested()
    signal openSnapshotsRequested()

    readonly property bool narrow: width < 760

    ScrollView {
        anchors.fill: parent
        anchors.margins: 20
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            spacing: 16

            // ---------------------------------------------------------------
            // 1. Status Hero Card (4px semantic stripe)
            // ---------------------------------------------------------------
            Rectangle {
                id: heroCard
                objectName: "heroCard"
                Layout.fillWidth: true
                implicitHeight: heroRow.implicitHeight + 32
                radius: Math.min(10, Math.max(4, theme.radius))
                color: theme.colors.lighter_background || theme.background
                border.color: Qt.alpha(theme.colors.selection, 0.7)
                border.width: 1
                clip: true

                readonly property color stripeColor: {
                    if (backend.heroState === "failed") return theme.colors.red || "#f7768e"
                    if (backend.heroState === "running") return theme.colors.blue || "#7aa2f7"
                    if (backend.heroState === "attention") return theme.colors.yellow || "#e0af68"
                    return theme.colors.green || "#9ece6a"
                }

                Rectangle {
                    width: 4
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    color: heroCard.stripeColor
                }

                RowLayout {
                    id: heroRow
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 18
                    anchors.topMargin: 16
                    anchors.bottomMargin: 16
                    spacing: 16

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Rectangle {
                                implicitWidth: statePillLabel.implicitWidth + 14
                                implicitHeight: 22
                                radius: 11
                                color: Qt.alpha(heroCard.stripeColor, 0.18)
                                border.color: Qt.alpha(heroCard.stripeColor, 0.5)

                                Label {
                                    id: statePillLabel
                                    anchors.centerIn: parent
                                    text: {
                                        if (backend.heroState === "failed") return qsTr("Action Needed")
                                        if (backend.heroState === "running") return qsTr("Running")
                                        if (backend.heroState === "attention") return qsTr("Attention")
                                        return qsTr("Protected")
                                    }
                                    font.pixelSize: Math.max(10, theme.textSize - 1)
                                    font.bold: true
                                    color: heroCard.stripeColor
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: backend.repoTargetLabel
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                                elide: Text.ElideRight
                            }
                        }

                        Label {
                            objectName: "headline"
                            Layout.fillWidth: true
                            text: backend.statusHeadline
                            font.pixelSize: Math.max(20, theme.textSize + 9)
                            font.bold: true
                            color: theme.foreground
                            wrapMode: Text.Wrap
                        }

                        Label {
                            Layout.fillWidth: true
                            text: backend.statusSubline
                            font.pixelSize: theme.textSize
                            color: theme.colors.dark_foreground || theme.foreground
                            wrapMode: Text.Wrap
                        }

                        Flow {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            spacing: 16

                            Label {
                                text: qsTr("Last duration: %1").arg(backend.lastDurationText)
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                            }
                            Label {
                                text: qsTr("Next run: %1").arg(backend.nextRunText)
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 8

                        Button {
                            id: backupNowBtn
                            objectName: "backupNowButton"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 148
                            text: backend.jobActive ? qsTr("View Progress") : qsTr("Back Up Now")
                            highlighted: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: backend.jobActive ? page.openActivityRequested(0) : backend.startBackupNow()
                            contentItem: Label {
                                text: backupNowBtn.text
                                font: backupNowBtn.font
                                color: theme.accentForeground
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }

                        Button {
                            objectName: "pauseOrCancelButton"
                            Layout.fillWidth: true
                            text: backend.jobActive
                                  ? qsTr("Cancel Job")
                                  : (backend.schedulePaused ? qsTr("Resume Schedule") : qsTr("Pause Schedule"))
                            flat: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: backend.jobActive ? backend.cancelActiveJob() : backend.togglePauseSchedule()
                        }
                    }
                }
            }

            // Inline Unlock Bar when locked on a System profile
            BannerCard {
                objectName: "inlineUnlockBar"
                visible: backend.isSystemProfile && !backend.unlocked
                Layout.fillWidth: true
                severity: "info"
                title: qsTr("System repository is locked")
                message: qsTr("Systemd schedule, mount health, and journald logs are live without root. Unlock to load snapshot metrics, storage analytics, and file browsing.")
                primaryText: backend.unlocking ? qsTr("Unlocking…") : qsTr("Unlock Repository (U)")
                onPrimaryClicked: backend.unlockRepository()
            }

            // ---------------------------------------------------------------
            // 2. KPI Strip (4 cards, wraps 2x2 on narrow)
            // ---------------------------------------------------------------
            GridLayout {
                Layout.fillWidth: true
                columns: page.narrow ? 2 : 4
                columnSpacing: 12
                rowSpacing: 12

                // KPI 1: Snapshots
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 102
                    radius: Math.min(8, Math.max(4, theme.radius))
                    color: theme.colors.lighter_background || theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.6)

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.openSnapshotsRequested()
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 4

                        Label {
                            text: qsTr("SNAPSHOTS")
                            font.pixelSize: 10
                            font.bold: true
                            color: theme.colors.muted || theme.foreground
                        }
                        Label {
                            text: backend.unlocked ? String(backend.snapshotCount) : qsTr("Locked")
                            font.pixelSize: 22
                            font.bold: true
                            color: theme.foreground
                        }
                        Label {
                            Layout.fillWidth: true
                            text: backend.unlocked
                                  ? qsTr("Latest %1 · %2 pinned").arg(backend.latestSnapshotText).arg(backend.pinnedCount)
                                  : qsTr("Unlock to inspect")
                            font.pixelSize: Math.max(10, theme.textSize - 1)
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideRight
                        }
                    }
                }

                // KPI 2: Stored Footprint
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 102
                    radius: Math.min(8, Math.max(4, theme.radius))
                    color: theme.colors.lighter_background || theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.6)

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 4

                        Label {
                            text: qsTr("STORED FOOTPRINT")
                            font.pixelSize: 10
                            font.bold: true
                            color: theme.colors.muted || theme.foreground
                        }
                        Label {
                            text: backend.storedFootprintText
                            font.pixelSize: 22
                            font.bold: true
                            color: theme.foreground
                        }
                        Label {
                            Layout.fillWidth: true
                            text: backend.logicalFootprintText
                            font.pixelSize: Math.max(10, theme.textSize - 1)
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideRight
                        }
                    }
                }

                // KPI 3: Efficiency (dedup × compression dual bar)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 102
                    radius: Math.min(8, Math.max(4, theme.radius))
                    color: theme.colors.lighter_background || theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.6)

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("EFFICIENCY")
                                font.pixelSize: 10
                                font.bold: true
                                color: theme.colors.muted || theme.foreground
                            }
                            Label {
                                text: backend.unlocked ? qsTr("saved") : ""
                                font.pixelSize: 10
                                color: theme.colors.green || "#9ece6a"
                            }
                        }

                        Label {
                            text: backend.savingsPercentText
                            font.pixelSize: 22
                            font.bold: true
                            color: backend.unlocked ? (theme.colors.green || "#9ece6a") : theme.foreground
                        }

                        // Dual bar: dedup + compression
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 6
                            radius: 3
                            color: Qt.alpha(theme.colors.selection, 0.55)
                            clip: true

                            RowLayout {
                                anchors.fill: parent
                                spacing: 2
                                Rectangle {
                                    Layout.fillHeight: true
                                    Layout.preferredWidth: parent.width * backend.dedupBarFraction * 0.65
                                    color: theme.colors.blue || "#7aa2f7"
                                    radius: 3
                                }
                                Rectangle {
                                    Layout.fillHeight: true
                                    Layout.preferredWidth: parent.width * backend.compressionBarFraction * 0.35
                                    color: theme.accent
                                    radius: 3
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: backend.unlocked
                                  ? (backend.dedupRatioText + " · " + backend.compressionRatioText)
                                  : qsTr("Dedup & compression")
                            font.pixelSize: Math.max(10, theme.textSize - 2)
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideRight
                        }
                    }
                }

                // KPI 4: Schedule & Maintenance
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 102
                    radius: Math.min(8, Math.max(4, theme.radius))
                    color: theme.colors.lighter_background || theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.6)

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 4

                        Label {
                            text: qsTr("SCHEDULE & MAINT")
                            font.pixelSize: 10
                            font.bold: true
                            color: theme.colors.muted || theme.foreground
                        }
                        Label {
                            text: backend.scheduleStatusText
                            font.pixelSize: 20
                            font.bold: true
                            color: backend.schedulePaused ? (theme.colors.yellow || "#e0af68") : theme.foreground
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            Layout.fillWidth: true
                            text: backend.maintenanceStatusText
                            font.pixelSize: Math.max(10, theme.textSize - 1)
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            // ---------------------------------------------------------------
            // 3. Lower 2-Column Grid: Sources & Mount Health | Recent Activity
            // ---------------------------------------------------------------
            GridLayout {
                Layout.fillWidth: true
                columns: page.narrow ? 1 : 2
                columnSpacing: 16
                rowSpacing: 16

                // Left Card: Sources & 3-State Mount Health
                Rectangle {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    implicitHeight: sourcesCol.implicitHeight + 28
                    radius: Math.min(10, Math.max(4, theme.radius))
                    color: theme.colors.lighter_background || theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.6)

                    ColumnLayout {
                        id: sourcesCol
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Sources & Mount Health")
                                font.pixelSize: theme.textSize + 2
                                font.bold: true
                                color: theme.foreground
                            }
                            Button {
                                text: qsTr("Manage")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                onClicked: page.openSourcesRequested()
                            }
                        }

                        // Network / NAS Mount 3-state Card
                        Rectangle {
                            id: nasHealthCard
                            objectName: "nasHealthCard"
                            visible: backend.hasNetworkMount
                            Layout.fillWidth: true
                            implicitHeight: nasCol.implicitHeight + 20
                            radius: Math.min(8, Math.max(4, theme.radius))

                            readonly property bool isOfflineSafely: backend.nasMountState === "offline_safely"
                            readonly property color stateColor: {
                                if (backend.nasMountState === "mounted") return theme.colors.green || "#9ece6a"
                                if (backend.nasMountState === "path_missing") return theme.colors.red || "#f7768e"
                                return theme.colors.blue || theme.colors.muted || "#7aa2f7"
                            }
                            readonly property string stateBadgeText: {
                                if (backend.nasMountState === "mounted") return qsTr("Mounted")
                                if (backend.nasMountState === "path_missing") return qsTr("Path Missing")
                                if (backend.nasMountState === "offline_safely") return qsTr("Offline · Skipped Safely")
                                return qsTr("Checking…")
                            }

                            color: isOfflineSafely
                                   ? Qt.alpha(theme.foreground, theme.light ? 0.04 : 0.05)
                                   : Qt.alpha(stateColor, theme.light ? 0.08 : 0.12)
                            border.color: isOfflineSafely
                                          ? Qt.alpha(theme.foreground, 0.20)
                                          : Qt.alpha(stateColor, 0.45)

                            ColumnLayout {
                                id: nasCol
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Label {
                                        Layout.fillWidth: true
                                        LayoutMirroring.enabled: false
                                        horizontalAlignment: Text.AlignLeft
                                        text: backend.nasHostLabel
                                        font.bold: true
                                        font.pixelSize: theme.textSize
                                        color: theme.foreground
                                        elide: Text.ElideRight
                                    }

                                    Rectangle {
                                        objectName: "nasStatePill"
                                        implicitWidth: nasPillLbl.implicitWidth + 14
                                        implicitHeight: 22
                                        radius: 11
                                        color: nasHealthCard.isOfflineSafely
                                               ? Qt.alpha(theme.colors.blue || theme.foreground, 0.14)
                                               : Qt.alpha(nasHealthCard.stateColor, 0.22)
                                        border.color: nasHealthCard.isOfflineSafely
                                                      ? Qt.alpha(theme.foreground, 0.25)
                                                      : Qt.alpha(nasHealthCard.stateColor, 0.55)

                                        Label {
                                            id: nasPillLbl
                                            objectName: "nasStateLabel"
                                            anchors.centerIn: parent
                                            text: nasHealthCard.stateBadgeText
                                            font.pixelSize: Math.max(10, theme.textSize - 1)
                                            font.bold: true
                                            color: nasHealthCard.isOfflineSafely
                                                   ? (theme.colors.dark_foreground || theme.foreground)
                                                   : nasHealthCard.stateColor
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: backend.nasMountDetail
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    color: theme.colors.dark_foreground || theme.foreground
                                    wrapMode: Text.Wrap
                                }

                                Button {
                                    visible: backend.nasMountState === "path_missing"
                                    text: qsTr("Inspect Failure Diagnostics →")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    onClicked: page.openActivityRequested(0)
                                }
                            }
                        }

                        // Local Paths list
                        Label {
                            text: qsTr("LOCAL PATHS")
                            font.pixelSize: 10
                            font.bold: true
                            color: theme.colors.muted || theme.foreground
                        }

                        Repeater {
                            model: backend.localSourceModel
                            delegate: RowLayout {
                                required property string path
                                required property string sizeText
                                required property string healthState

                                Layout.fillWidth: true
                                spacing: 8

                                Rectangle {
                                    Layout.preferredWidth: 7
                                    Layout.preferredHeight: 7
                                    radius: 4
                                    color: healthState === "mounted"
                                           ? (theme.colors.green || "#9ece6a")
                                           : (theme.colors.red || "#f7768e")
                                }

                                Label {
                                    Layout.fillWidth: true
                                    LayoutMirroring.enabled: false
                                    horizontalAlignment: Text.AlignLeft
                                    text: path
                                    font.family: "monospace"
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    color: theme.foreground
                                    elide: Text.ElideMiddle
                                }

                                Label {
                                    text: sizeText
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    color: theme.colors.muted || theme.foreground
                                }
                            }
                        }

                        Label {
                            visible: backend.localSourceModel.count === 0
                            text: qsTr("No local sources configured.")
                            font.pixelSize: theme.textSize
                            color: theme.colors.muted || theme.foreground
                        }
                    }
                }

                // Right Card: Recent Activity (Last 5 runs)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    implicitHeight: recentCol.implicitHeight + 28
                    radius: Math.min(10, Math.max(4, theme.radius))
                    color: theme.colors.lighter_background || theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.6)

                    ColumnLayout {
                        id: recentCol
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Recent Activity")
                                font.pixelSize: theme.textSize + 2
                                font.bold: true
                                color: theme.foreground
                            }
                            Button {
                                text: qsTr("All Logs")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                onClicked: page.openActivityRequested(0)
                            }
                        }

                        Repeater {
                            model: backend.recentRunModel
                            delegate: Rectangle {
                                id: runRow
                                required property int index
                                required property string startTimeText
                                required property string durationText
                                required property string outcome
                                required property string summary
                                required property string bytesText

                                readonly property color outcomeColor: {
                                    if (outcome === "failed") return theme.colors.red || "#f7768e"
                                    if (outcome === "warning") return theme.colors.yellow || "#e0af68"
                                    if (outcome === "success_nas_offline") return theme.colors.blue || "#7aa2f7"
                                    return theme.colors.green || "#9ece6a"
                                }

                                Layout.fillWidth: true
                                implicitHeight: runRowCol.implicitHeight + 16
                                radius: Math.min(6, Math.max(4, theme.radius))
                                color: runHover.hovered ? Qt.alpha(theme.colors.selection, 0.45) : Qt.alpha(theme.background, 0.45)
                                border.color: Qt.alpha(theme.colors.selection, 0.45)

                                HoverHandler { id: runHover }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: page.openActivityRequested(runRow.index)
                                }

                                ColumnLayout {
                                    id: runRowCol
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 3

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8

                                        Rectangle {
                                            Layout.preferredWidth: 8
                                            Layout.preferredHeight: 8
                                            radius: 4
                                            color: runRow.outcomeColor
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: runRow.startTimeText
                                            font.bold: true
                                            font.pixelSize: Math.max(11, theme.textSize - 1)
                                            color: theme.foreground
                                        }

                                        Label {
                                            text: runRow.durationText + " · " + runRow.bytesText
                                            font.pixelSize: Math.max(10, theme.textSize - 1)
                                            color: theme.colors.muted || theme.foreground
                                        }
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: runRow.summary
                                        font.pixelSize: Math.max(11, theme.textSize - 1)
                                        color: theme.colors.dark_foreground || theme.foreground
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }

                        Label {
                            visible: backend.recentRunModel.count === 0
                            text: qsTr("No recent backup runs found in journald.")
                            font.pixelSize: theme.textSize
                            color: theme.colors.muted || theme.foreground
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                    }
                }
            }
        }
    }
}
