import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: page

    signal openEstimateRequested()

    property bool showDiffPreview: false

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: parent.width
                anchors.margins: 20
                spacing: 16

                Item { Layout.preferredHeight: 4 }

                // -----------------------------------------------------------
                // Card 1: Backup Sources (Local + Network/Removable)
                // -----------------------------------------------------------
                Rectangle {
                    Layout.fillWidth: true
                    Layout.leftMargin: 20
                    Layout.rightMargin: 20
                    implicitHeight: sourcesCardCol.implicitHeight + 32
                    radius: Math.min(10, Math.max(4, theme.radius))
                    color: theme.colors.lighter_background || theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.65)

                    ColumnLayout {
                        id: sourcesCardCol
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Backup Sources")
                                    font.pixelSize: theme.textSize + 4
                                    font.bold: true
                                    color: theme.foreground
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Adding a folder runs a dry-run estimate first. Removing a folder preserves existing snapshots until retention expires.")
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    color: theme.colors.muted || theme.foreground
                                    wrapMode: Text.Wrap
                                }
                            }

                            Button {
                                id: addFolderBtn
                                objectName: "addSourceFolderButton"
                                text: qsTr("+ Add Folder…")
                                highlighted: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.requestAddSourceFolder()
                                contentItem: Label {
                                    text: addFolderBtn.text
                                    font: addFolderBtn.font
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }

                        // Local Paths Section
                        Label {
                            text: qsTr("LOCAL FOLDERS (%1)").arg(backend.localSourceModel.count)
                            font.pixelSize: 10
                            font.bold: true
                            color: theme.colors.muted || theme.foreground
                        }

                        Repeater {
                            model: backend.localSourceModel
                            delegate: Rectangle {
                                id: locRow
                                required property string path
                                required property string sizeText
                                required property string healthState
                                required property string latestSnapshotText
                                required property string stagedStatus

                                Layout.fillWidth: true
                                implicitHeight: 46
                                radius: Math.min(6, Math.max(4, theme.radius))
                                color: stagedStatus === "added"
                                       ? Qt.alpha(theme.colors.green || "#9ece6a", 0.14)
                                       : (stagedStatus === "removed"
                                          ? Qt.alpha(theme.colors.red || "#f7768e", 0.12)
                                          : Qt.alpha(theme.background, 0.45))
                                border.color: stagedStatus === "added"
                                              ? Qt.alpha(theme.colors.green || "#9ece6a", 0.5)
                                              : (stagedStatus === "removed"
                                                 ? Qt.alpha(theme.colors.red || "#f7768e", 0.5)
                                                 : Qt.alpha(theme.colors.selection, 0.45))

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 8
                                    spacing: 10

                                    Rectangle {
                                        Layout.preferredWidth: 8
                                        Layout.preferredHeight: 8
                                        radius: 4
                                        color: locRow.healthState === "mounted"
                                               ? (theme.colors.green || "#9ece6a")
                                               : (theme.colors.red || "#f7768e")
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        LayoutMirroring.enabled: false
                                        horizontalAlignment: Text.AlignLeft
                                        text: locRow.path
                                        font.family: "monospace"
                                        font.pixelSize: theme.textSize
                                        font.strikeout: locRow.stagedStatus === "removed"
                                        color: theme.foreground
                                        elide: Text.ElideMiddle
                                    }

                                    Label {
                                        visible: locRow.stagedStatus.length > 0
                                        text: locRow.stagedStatus === "added" ? qsTr("Staged Add") : qsTr("Staged Remove")
                                        font.pixelSize: 10
                                        font.bold: true
                                        color: locRow.stagedStatus === "added"
                                               ? (theme.colors.green || "#9ece6a")
                                               : (theme.colors.red || "#f7768e")
                                    }

                                    Label {
                                        text: locRow.sizeText
                                        font.pixelSize: Math.max(11, theme.textSize - 1)
                                        color: theme.colors.muted || theme.foreground
                                    }

                                    Button {
                                        text: qsTr("Estimate")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: {
                                            backend.runEstimate(locRow.path, false)
                                            page.openEstimateRequested()
                                        }
                                    }

                                    Button {
                                        text: locRow.stagedStatus === "removed" ? qsTr("Keep") : qsTr("Remove")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: {
                                            if (locRow.stagedStatus === "removed")
                                                backend.stageAddSource(locRow.path, false, false)
                                            else
                                                backend.stageRemoveSource(locRow.path)
                                        }
                                    }
                                }
                            }
                        }

                        // Network / Removable Section
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 8
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("NETWORK & REMOVABLE MOUNTS (%1)").arg(backend.networkSourceModel.count)
                                font.pixelSize: 10
                                font.bold: true
                                color: theme.colors.muted || theme.foreground
                            }

                            Label {
                                visible: backend.hasNetworkMount
                                text: backend.nasHostLabel + " · " + (backend.nasMountState === "mounted"
                                                                      ? qsTr("Mounted")
                                                                      : (backend.nasMountState === "path_missing"
                                                                         ? qsTr("Path Missing")
                                                                         : qsTr("Offline · Skipped Safely")))
                                font.pixelSize: 11
                                font.bold: true
                                color: backend.nasMountState === "mounted"
                                       ? (theme.colors.green || "#9ece6a")
                                       : (backend.nasMountState === "path_missing"
                                          ? (theme.colors.red || "#f7768e")
                                          : (theme.colors.blue || "#7aa2f7"))
                            }
                        }

                        Repeater {
                            model: backend.networkSourceModel
                            delegate: Rectangle {
                                id: netRow
                                required property string path
                                required property string sizeText
                                required property string healthState
                                required property bool skipWhenOffline
                                required property string stagedStatus

                                readonly property color stColor: {
                                    if (healthState === "mounted") return theme.colors.green || "#9ece6a"
                                    if (healthState === "path_missing") return theme.colors.red || "#f7768e"
                                    return theme.colors.blue || "#7aa2f7"
                                }

                                Layout.fillWidth: true
                                implicitHeight: 46
                                radius: Math.min(6, Math.max(4, theme.radius))
                                color: stagedStatus === "removed"
                                       ? Qt.alpha(theme.colors.red || "#f7768e", 0.12)
                                       : Qt.alpha(theme.background, 0.45)
                                border.color: Qt.alpha(stColor, 0.45)

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 8
                                    spacing: 10

                                    Rectangle {
                                        Layout.preferredWidth: 8
                                        Layout.preferredHeight: 8
                                        radius: 4
                                        color: netRow.stColor
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        LayoutMirroring.enabled: false
                                        horizontalAlignment: Text.AlignLeft
                                        text: netRow.path
                                        font.family: "monospace"
                                        font.pixelSize: theme.textSize
                                        font.strikeout: netRow.stagedStatus === "removed"
                                        color: theme.foreground
                                        elide: Text.ElideMiddle
                                    }

                                    Rectangle {
                                        visible: netRow.skipWhenOffline
                                        implicitWidth: skipLbl.implicitWidth + 10
                                        implicitHeight: 20
                                        radius: 4
                                        color: Qt.alpha(theme.colors.selection, 0.45)
                                        Label {
                                            id: skipLbl
                                            anchors.centerIn: parent
                                            text: qsTr("Skip if offline")
                                            font.pixelSize: 10
                                            color: theme.colors.muted || theme.foreground
                                        }
                                    }

                                    Label {
                                        text: netRow.sizeText
                                        font.pixelSize: Math.max(11, theme.textSize - 1)
                                        color: theme.colors.muted || theme.foreground
                                    }

                                    Button {
                                        text: qsTr("Estimate")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: {
                                            backend.runEstimate(netRow.path, false)
                                            page.openEstimateRequested()
                                        }
                                    }

                                    Button {
                                        text: qsTr("Remove")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.stageRemoveSource(netRow.path)
                                    }
                                }
                            }
                        }

                        Label {
                            visible: backend.networkSourceModel.count === 0
                            text: qsTr("No network or removable mount folders configured.")
                            font.pixelSize: theme.textSize
                            color: theme.colors.muted || theme.foreground
                        }
                    }
                }

                // -----------------------------------------------------------
                // Card 2: Schedule & Triggers (Systemd Timer Drop-In Editor)
                // -----------------------------------------------------------
                Rectangle {
                    Layout.fillWidth: true
                    Layout.leftMargin: 20
                    Layout.rightMargin: 20
                    Layout.bottomMargin: 20
                    implicitHeight: schedCol.implicitHeight + 32
                    radius: Math.min(10, Math.max(4, theme.radius))
                    color: theme.colors.lighter_background || theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.65)

                    ColumnLayout {
                        id: schedCol
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: qsTr("Backup Schedule & Triggers")
                                    font.pixelSize: theme.textSize + 4
                                    font.bold: true
                                    color: theme.foreground
                                }
                                Label {
                                    text: qsTr("Writes a validated systemd timer drop-in without modifying the base unit.")
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    color: theme.colors.muted || theme.foreground
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                }
                            }

                            Rectangle {
                                implicitWidth: niceLbl.implicitWidth + 14
                                implicitHeight: 24
                                radius: 12
                                color: Qt.alpha(theme.colors.selection, 0.5)
                                Label {
                                    id: niceLbl
                                    anchors.centerIn: parent
                                    text: backend.scheduleNiceLabel
                                    font.pixelSize: 11
                                    color: theme.colors.dark_foreground || theme.foreground
                                }
                            }

                            Switch {
                                checked: !backend.schedulePaused
                                text: backend.schedulePaused ? qsTr("Paused") : qsTr("Active")
                                onToggled: backend.togglePauseSchedule()
                            }
                        }

                        // Cadence selector pills
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Repeater {
                                model: [
                                    { id: "hourly", label: qsTr("Hourly") },
                                    { id: "daily", label: qsTr("Daily") },
                                    { id: "twice_daily", label: qsTr("Twice Daily") },
                                    { id: "custom", label: qsTr("Custom OnCalendar") }
                                ]
                                delegate: Button {
                                    id: cadBtn
                                    required property var modelData
                                    readonly property bool sel: backend.scheduleCadence === modelData.id
                                    text: modelData.label
                                    highlighted: sel
                                    flat: !sel
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: backend.scheduleCadence = modelData.id
                                    contentItem: Label {
                                        text: cadBtn.text
                                        font: cadBtn.font
                                        color: cadBtn.sel ? theme.accentForeground : theme.foreground
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: page.width < 820 ? 1 : 3
                            columnSpacing: 14
                            rowSpacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label {
                                    text: backend.scheduleCadence === "custom" ? qsTr("OnCalendar Expression") : qsTr("Time of Day (HH:MM)")
                                    font.pixelSize: 11
                                    color: theme.colors.muted || theme.foreground
                                }
                                TextField {
                                    Layout.fillWidth: true
                                    LayoutMirroring.enabled: false
                                    horizontalAlignment: Text.AlignLeft
                                    text: backend.scheduleCadence === "custom" ? backend.scheduleOnCalendar : backend.scheduleTime
                                    font.family: "monospace"
                                    onTextEdited: {
                                        if (backend.scheduleCadence === "custom")
                                            backend.scheduleOnCalendar = text
                                        else
                                            backend.scheduleTime = text
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label {
                                    text: qsTr("Randomized Delay (Jitter)")
                                    font.pixelSize: 11
                                    color: theme.colors.muted || theme.foreground
                                }
                                TextField {
                                    Layout.fillWidth: true
                                    LayoutMirroring.enabled: false
                                    horizontalAlignment: Text.AlignLeft
                                    text: backend.scheduleRandomizedDelay
                                    font.family: "monospace"
                                    onTextEdited: backend.scheduleRandomizedDelay = text
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignBottom
                                CheckBox {
                                    checked: backend.schedulePersistent
                                    text: qsTr("Persistent (catch up missed runs)")
                                    onToggled: backend.schedulePersistent = checked
                                }
                            }
                        }

                        BannerCard {
                            visible: backend.scheduleValidationError.length > 0
                            Layout.fillWidth: true
                            severity: "error"
                            title: qsTr("Invalid Schedule Expression")
                            message: backend.scheduleValidationError
                        }

                        // Next 3 scheduled runs preview
                        Rectangle {
                            visible: backend.scheduleNextRuns.length > 0
                            Layout.fillWidth: true
                            implicitHeight: nextCol.implicitHeight + 16
                            radius: Math.min(6, Math.max(4, theme.radius))
                            color: Qt.alpha(theme.background, 0.55)
                            border.color: Qt.alpha(theme.colors.selection, 0.45)

                            ColumnLayout {
                                id: nextCol
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 4

                                Label {
                                    text: qsTr("NEXT 3 SCHEDULED RUNS (%1)").arg(backend.scheduleOnCalendar)
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: theme.colors.muted || theme.foreground
                                }

                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 16
                                    Repeater {
                                        model: backend.scheduleNextRuns
                                        delegate: Label {
                                            required property string modelData
                                            LayoutMirroring.enabled: false
                                            text: "• " + modelData
                                            font.family: "monospace"
                                            font.pixelSize: Math.max(11, theme.textSize - 1)
                                            color: theme.foreground
                                        }
                                    }
                                }
                            }
                        }

                        RowLayout {
                            visible: backend.scheduleHasChanges
                            Layout.fillWidth: true
                            spacing: 8
                            Item { Layout.fillWidth: true }
                            Button {
                                text: qsTr("Discard")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.discardScheduleChanges()
                            }
                            Button {
                                id: applySchedBtn
                                text: qsTr("Save Schedule")
                                highlighted: true
                                enabled: backend.scheduleValidationError.length === 0
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.applyScheduleChanges()
                                contentItem: Label {
                                    text: applySchedBtn.text
                                    font: applySchedBtn.font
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

        // -------------------------------------------------------------------
        // Sticky Bottom Unsaved Changes Atomic Diff Bar
        // -------------------------------------------------------------------
        Rectangle {
            id: unsavedBar
            objectName: "unsavedSourceDiffBar"
            visible: backend.hasUnsavedSourceChanges
            Layout.fillWidth: true
            implicitHeight: diffBarCol.implicitHeight + 24
            color: theme.colors.lighter_background || theme.background
            border.color: theme.accent
            border.width: 1

            ColumnLayout {
                id: diffBarCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        text: backend.unsavedChangesSummary
                        font.bold: true
                        font.pixelSize: theme.textSize
                        color: theme.foreground
                        elide: Text.ElideRight
                    }

                    Button {
                        text: page.showDiffPreview ? qsTr("Hide Diff") : qsTr("Preview Diff")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        onClicked: page.showDiffPreview = !page.showDiffPreview
                    }

                    Button {
                        objectName: "discardSourceDiffButton"
                        text: qsTr("Discard")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        onClicked: {
                            page.showDiffPreview = false
                            backend.discardStagedSourceChanges()
                        }
                    }

                    Button {
                        id: applyDiffBtn
                        objectName: "applySourceDiffButton"
                        text: qsTr("Apply Atomically")
                        highlighted: true
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: theme.radius
                        onClicked: {
                            page.showDiffPreview = false
                            backend.applyStagedSourceChanges()
                        }
                        contentItem: Label {
                            text: applyDiffBtn.text
                            font: applyDiffBtn.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                Rectangle {
                    visible: page.showDiffPreview && backend.unsavedDiffPreview.length > 0
                    Layout.fillWidth: true
                    implicitHeight: diffText.implicitHeight + 16
                    radius: 4
                    color: theme.background
                    border.color: Qt.alpha(theme.colors.selection, 0.55)

                    Label {
                        id: diffText
                        anchors.fill: parent
                        anchors.margins: 8
                        LayoutMirroring.enabled: false
                        horizontalAlignment: Text.AlignLeft
                        text: backend.unsavedDiffPreview
                        font.family: "monospace"
                        font.pixelSize: Math.max(11, theme.textSize - 1)
                        color: theme.foreground
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
}
