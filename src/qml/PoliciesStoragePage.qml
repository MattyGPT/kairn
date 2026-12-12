import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
// qmllint disable import
import Kairn 1.0
// qmllint enable import

Item {
    id: page

    signal openEstimateRequested()

    property int subTab: backend.initialSubTab // 0=Retention, 1=Ignore Rules, 2=Storage Analytics, 3=Maintenance & Repo

    // Centered Unlock Card when system repo is locked
    Rectangle {
        visible: backend.isSystemProfile && !backend.unlocked
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 440)
        implicitHeight: lockPolCol.implicitHeight + 40
        radius: Math.min(10, Math.max(4, theme.radius))
        color: theme.colors.lighter_background || theme.background
        border.color: Qt.alpha(theme.colors.selection, 0.7)

        ColumnLayout {
            id: lockPolCol
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Unlock Repository to Manage Policies & Storage")
                font.pixelSize: theme.textSize + 4
                font.bold: true
                color: theme.foreground
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Retention rules, ignore patterns, deduplication analytics, and integrity verification read live repository metadata.")
                font.pixelSize: theme.textSize
                color: theme.colors.muted || theme.foreground
                wrapMode: Text.Wrap
            }

            Button {
                id: unlockPolBtn
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Unlock Repository (U)")
                highlighted: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: backend.unlockRepository()
                contentItem: Label {
                    text: unlockPolBtn.text
                    font: unlockPolBtn.font
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    ColumnLayout {
        visible: !backend.isSystemProfile || backend.unlocked
        anchors.fill: parent
        anchors.margins: 20
        spacing: 14

        // Segmented Sub-Tab Header + Policy Scope Selector
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Repeater {
                model: [
                    { idx: 0, label: qsTr("Retention") },
                    { idx: 1, label: qsTr("Ignore Rules") },
                    { idx: 2, label: qsTr("Storage Analytics") },
                    { idx: 3, label: qsTr("Maintenance & Repo") }
                ]
                delegate: Button {
                    id: tabBtn
                    required property var modelData
                    objectName: "policySubTab_" + modelData.idx
                    readonly property bool active: page.subTab === modelData.idx
                    text: modelData.label
                    highlighted: active
                    flat: !active
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: page.subTab = modelData.idx
                    contentItem: Label {
                        text: tabBtn.text
                        font: tabBtn.font
                        color: tabBtn.active ? theme.accentForeground : theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }

            Item { Layout.fillWidth: true }

            RowLayout {
                visible: page.subTab === 0 || page.subTab === 1
                spacing: 8

                Label {
                    text: qsTr("Scope:")
                    font.pixelSize: Math.max(11, theme.textSize - 1)
                    color: theme.colors.muted || theme.foreground
                }

                ComboBox {
                    Layout.preferredWidth: 210
                    model: backend.policyTargets
                    currentIndex: Math.max(0, backend.policyTargets.indexOf(backend.selectedPolicyTarget))
                    displayText: currentText === "global" ? qsTr("Global Default") : currentText
                    onActivated: backend.selectedPolicyTarget = currentText
                }
            }
        }

        // Content Stack
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: page.subTab

            // ===============================================================
            // Sub-Tab 0: Retention Policy
            // ===============================================================
            Item {
                ScrollView {
                    anchors.fill: parent
                    contentWidth: availableWidth
                    clip: true

                    ColumnLayout {
                        width: parent.width
                        spacing: 14

                        BannerCard {
                            Layout.fillWidth: true
                            severity: "info"
                            title: backend.policyIsGlobal
                                   ? qsTr("Global Retention Schedule")
                                   : qsTr("Source Override: %1").arg(backend.selectedPolicyTarget)
                            message: backend.retentionSummary
                        }

                        BannerCard {
                            visible: backend.retentionPruneRisk
                            objectName: "retentionPruneWarning"
                            Layout.fillWidth: true
                            severity: "warning"
                            title: qsTr("Lowering Retention Exposes Snapshots to Pruning")
                            message: qsTr("Saving a lower retention count will allow Kopia's next maintenance run to prune older unpinned snapshots.")
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: page.width < 900 ? 2 : 3
                            columnSpacing: 12
                            rowSpacing: 12

                            Repeater {
                                model: [
                                    { key: "keepLatest", label: qsTr("Keep Latest"), val: backend.keepLatest, ov: backend.keepLatestOverridden },
                                    { key: "keepHourly", label: qsTr("Keep Hourly"), val: backend.keepHourly, ov: backend.keepHourlyOverridden },
                                    { key: "keepDaily", label: qsTr("Keep Daily"), val: backend.keepDaily, ov: backend.keepDailyOverridden },
                                    { key: "keepWeekly", label: qsTr("Keep Weekly"), val: backend.keepWeekly, ov: backend.keepWeeklyOverridden },
                                    { key: "keepMonthly", label: qsTr("Keep Monthly"), val: backend.keepMonthly, ov: backend.keepMonthlyOverridden },
                                    { key: "keepAnnual", label: qsTr("Keep Annual"), val: backend.keepAnnual, ov: backend.keepAnnualOverridden }
                                ]

                                delegate: Rectangle {
                                    id: retCard
                                    required property var modelData
                                    Layout.fillWidth: true
                                    implicitHeight: 96
                                    radius: Math.min(8, Math.max(4, theme.radius))
                                    color: theme.colors.lighter_background || theme.background
                                    border.color: (!backend.policyIsGlobal && modelData.ov)
                                                  ? theme.accent
                                                  : Qt.alpha(theme.colors.selection, 0.6)

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: 12
                                        spacing: 6

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label {
                                                Layout.fillWidth: true
                                                text: retCard.modelData.label
                                                font.bold: true
                                                color: theme.foreground
                                            }
                                            Rectangle {
                                                visible: !backend.policyIsGlobal
                                                implicitWidth: inhLbl.implicitWidth + 10
                                                implicitHeight: 18
                                                radius: 4
                                                color: retCard.modelData.ov
                                                       ? Qt.alpha(theme.accent, 0.2)
                                                       : Qt.alpha(theme.colors.selection, 0.45)
                                                Label {
                                                    id: inhLbl
                                                    anchors.centerIn: parent
                                                    text: retCard.modelData.ov ? qsTr("Overridden") : qsTr("Inherited")
                                                    font.pixelSize: 9
                                                    font.bold: true
                                                    color: retCard.modelData.ov ? theme.accent : (theme.colors.muted || theme.foreground)
                                                }
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            SpinBox {
                                                Layout.fillWidth: true
                                                from: 0
                                                to: 999
                                                value: retCard.modelData.val
                                                onValueModified: {
                                                    if (retCard.modelData.key === "keepLatest") backend.keepLatest = value
                                                    else if (retCard.modelData.key === "keepHourly") backend.keepHourly = value
                                                    else if (retCard.modelData.key === "keepDaily") backend.keepDaily = value
                                                    else if (retCard.modelData.key === "keepWeekly") backend.keepWeekly = value
                                                    else if (retCard.modelData.key === "keepMonthly") backend.keepMonthly = value
                                                    else if (retCard.modelData.key === "keepAnnual") backend.keepAnnual = value
                                                }
                                            }
                                            Button {
                                                visible: !backend.policyIsGlobal && retCard.modelData.ov
                                                text: qsTr("Reset")
                                                flat: true
                                                focusPolicy: Qt.NoFocus
                                                onClicked: backend.resetPolicyField(retCard.modelData.key)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        RowLayout {
                            visible: backend.policyHasChanges
                            Layout.fillWidth: true
                            spacing: 8
                            Item { Layout.fillWidth: true }
                            Button {
                                text: qsTr("Discard")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.discardPolicyChanges()
                            }
                            Button {
                                id: saveRetBtn
                                text: qsTr("Save Policy")
                                highlighted: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.savePolicy()
                                contentItem: Label {
                                    text: saveRetBtn.text
                                    font: saveRetBtn.font
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }
                }
            }

            // ===============================================================
            // Sub-Tab 1: Ignore Rules
            // ===============================================================
            Item {
                ScrollView {
                    anchors.fill: parent
                    contentWidth: availableWidth
                    clip: true

                    ColumnLayout {
                        width: parent.width
                        spacing: 14

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: ignoreCol.implicitHeight + 28
                            radius: Math.min(8, Math.max(4, theme.radius))
                            color: theme.colors.lighter_background || theme.background
                            border.color: Qt.alpha(theme.colors.selection, 0.6)

                            ColumnLayout {
                                id: ignoreCol
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 12

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    TextField {
                                        id: ignoreInput
                                        Layout.fillWidth: true
                                        LayoutMirroring.enabled: false
                                        horizontalAlignment: Text.AlignLeft
                                        placeholderText: qsTr("Add ignore glob pattern (e.g. *.iso, build/)")
                                        font.family: "monospace"
                                        onAccepted: {
                                            backend.addIgnoreRule(text)
                                            text = ""
                                        }
                                    }

                                    Button {
                                        text: qsTr("Add Rule")
                                        focusPolicy: Qt.NoFocus
                                        onClicked: {
                                            backend.addIgnoreRule(ignoreInput.text)
                                            ignoreInput.text = ""
                                        }
                                    }

                                    Button {
                                        text: qsTr("Estimate Impact")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: {
                                            var tgt = backend.policyIsGlobal ? "/home/alex/Projects" : backend.selectedPolicyTarget
                                            backend.runEstimate(tgt, false)
                                            page.openEstimateRequested()
                                        }
                                    }
                                }

                                // 1-Click Ignore Presets
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Label {
                                        text: qsTr("1-click presets:")
                                        font.pixelSize: 11
                                        color: theme.colors.muted || theme.foreground
                                        height: 32
                                        verticalAlignment: Text.AlignVCenter
                                    }

                                    Button {
                                        text: qsTr("+ Caches")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.applyIgnorePreset("caches")
                                    }
                                    Button {
                                        text: qsTr("+ Build Artifacts")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.applyIgnorePreset("build")
                                    }
                                    Button {
                                        text: qsTr("+ Trash / Temp")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.applyIgnorePreset("temp")
                                    }
                                    Button {
                                        text: qsTr("+ Synology @eaDir")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.applyIgnorePreset("synology")
                                    }
                                }

                                // Pattern Chips / List
                                Repeater {
                                    model: backend.ignoreRules
                                    delegate: Rectangle {
                                        required property int index
                                        required property string modelData
                                        Layout.fillWidth: true
                                        implicitHeight: 34
                                        radius: 4
                                        color: Qt.alpha(theme.background, 0.55)
                                        border.color: Qt.alpha(theme.colors.selection, 0.45)

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 6
                                            Label {
                                                Layout.fillWidth: true
                                                LayoutMirroring.enabled: false
                                                horizontalAlignment: Text.AlignLeft
                                                text: modelData
                                                font.family: "monospace"
                                                color: theme.foreground
                                            }
                                            Button {
                                                text: "✕"
                                                flat: true
                                                focusPolicy: Qt.NoFocus
                                                onClicked: backend.removeIgnoreRule(index)
                                            }
                                        }
                                    }
                                }

                                // Dotfile & Cache Dir Toggles
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 16

                                    CheckBox {
                                        checked: backend.ignoreCacheDirs
                                        text: qsTr("Ignore CACHEDIR.TAG directories")
                                        onToggled: backend.ignoreCacheDirs = checked
                                    }
                                    CheckBox {
                                        checked: backend.dotIgnoreFiles.indexOf(".kopiaignore") >= 0
                                        text: qsTr("Respect .kopiaignore")
                                        onToggled: backend.toggleDotIgnoreFile(".kopiaignore")
                                    }
                                    CheckBox {
                                        checked: backend.dotIgnoreFiles.indexOf(".gitignore") >= 0
                                        text: qsTr("Respect .gitignore")
                                        onToggled: backend.toggleDotIgnoreFile(".gitignore")
                                    }
                                }

                                RowLayout {
                                    visible: backend.policyHasChanges
                                    Layout.fillWidth: true
                                    Item { Layout.fillWidth: true }
                                    Button {
                                        text: qsTr("Discard")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.discardPolicyChanges()
                                    }
                                    Button {
                                        id: saveIgnBtn
                                        text: qsTr("Save Ignore Rules")
                                        highlighted: true
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.savePolicy()
                                        contentItem: Label {
                                            text: saveIgnBtn.text
                                            font: saveIgnBtn.font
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
            }

            // ===============================================================
            // Sub-Tab 2: Storage Analytics (3 Custom Theme-Aware Charts)
            // ===============================================================
            Item {
                ScrollView {
                    anchors.fill: parent
                    contentWidth: availableWidth
                    clip: true

                    ColumnLayout {
                        width: parent.width
                        spacing: 14

                        // Chart 1: Efficiency Funnel
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 204
                            radius: Math.min(8, Math.max(4, theme.radius))
                            color: theme.colors.lighter_background || theme.background
                            border.color: Qt.alpha(theme.colors.selection, 0.6)

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Deduplication & Compression Funnel")
                                        font.bold: true
                                        font.pixelSize: theme.textSize + 2
                                        color: theme.foreground
                                    }
                                    Label {
                                        text: qsTr("%1 total saved (%2 · %3)")
                                                  .arg(backend.savingsPercentText, backend.dedupRatioText, backend.compressionRatioText)
                                        font.pixelSize: Math.max(11, theme.textSize - 1)
                                        font.bold: true
                                        color: theme.colors.green || "#9ece6a"
                                    }
                                }

                                // qmllint disable import
                                StorageChartItem {
                                    // qmllint enable import
                                    objectName: "funnelChart"
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    chartType: "funnel"
                                    series: backend.funnelSeries
                                    accentColor: theme.accent
                                    secondaryColor: theme.colors.blue || "#7aa2f7"
                                    successColor: theme.colors.green || "#9ece6a"
                                    foregroundColor: theme.foreground
                                    mutedColor: theme.colors.muted || "#71717a"
                                    trackColor: Qt.alpha(theme.colors.selection, 0.55)
                                    emptyLabel: qsTr("No funnel statistics available")
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: page.width < 920 ? 1 : 2
                            columnSpacing: 14
                            rowSpacing: 14

                            // Chart 2: Per-Source Footprint Bars
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 236
                                radius: Math.min(8, Math.max(4, theme.radius))
                                color: theme.colors.lighter_background || theme.background
                                border.color: Qt.alpha(theme.colors.selection, 0.6)

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 14
                                    spacing: 8

                                    Label {
                                        text: qsTr("Per-Source Storage Footprint")
                                        font.bold: true
                                        font.pixelSize: theme.textSize + 1
                                        color: theme.foreground
                                    }

                                    // qmllint disable import
                                    StorageChartItem {
                                        // qmllint enable import
                                        objectName: "sourcesChart"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        chartType: "sources"
                                        series: backend.sourceFootprintSeries
                                        accentColor: theme.accent
                                        secondaryColor: theme.colors.blue || "#7aa2f7"
                                        successColor: theme.colors.green || "#9ece6a"
                                        foregroundColor: theme.foreground
                                        mutedColor: theme.colors.muted || "#71717a"
                                        trackColor: Qt.alpha(theme.colors.selection, 0.55)
                                        emptyLabel: qsTr("No per-source data available")
                                    }
                                }
                            }

                            // Chart 3: 30-Run Storage Growth Trend
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 236
                                radius: Math.min(8, Math.max(4, theme.radius))
                                color: theme.colors.lighter_background || theme.background
                                border.color: Qt.alpha(theme.colors.selection, 0.6)

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 14
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("30-Run Storage Trend")
                                            font.bold: true
                                            font.pixelSize: theme.textSize + 1
                                            color: theme.foreground
                                        }
                                        Label {
                                            text: qsTr("Solid: Stored · Dashed: Logical")
                                            font.pixelSize: 10
                                            color: theme.colors.muted || theme.foreground
                                        }
                                    }

                                    // qmllint disable import
                                    StorageChartItem {
                                        // qmllint enable import
                                        objectName: "trendChart"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        chartType: "trend"
                                        series: backend.trendSeries
                                        accentColor: theme.accent
                                        secondaryColor: theme.colors.blue || "#7aa2f7"
                                        successColor: theme.colors.green || "#9ece6a"
                                        foregroundColor: theme.foreground
                                        mutedColor: theme.colors.muted || "#71717a"
                                        trackColor: Qt.alpha(theme.colors.selection, 0.55)
                                        emptyLabel: qsTr("No trend history available")
                                    }
                                }
                            }
                        }

                        // Repository Cryptographic Specs Card
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: specGrid.implicitHeight + 24
                            radius: Math.min(8, Math.max(4, theme.radius))
                            color: theme.colors.lighter_background || theme.background
                            border.color: Qt.alpha(theme.colors.selection, 0.6)

                            GridLayout {
                                id: specGrid
                                anchors.fill: parent
                                anchors.margins: 12
                                columns: page.width < 880 ? 2 : 4
                                columnSpacing: 16
                                rowSpacing: 8

                                ColumnLayout {
                                    Label { text: qsTr("ENCRYPTION"); font.pixelSize: 10; font.bold: true; color: theme.colors.muted || theme.foreground }
                                    Label { text: backend.repoEncryption || "—"; font.family: "monospace"; font.pixelSize: 11; color: theme.foreground }
                                }
                                ColumnLayout {
                                    Label { text: qsTr("CONTENT HASH"); font.pixelSize: 10; font.bold: true; color: theme.colors.muted || theme.foreground }
                                    Label { text: backend.repoHash || "—"; font.family: "monospace"; font.pixelSize: 11; color: theme.foreground }
                                }
                                ColumnLayout {
                                    Label { text: qsTr("SPLITTER"); font.pixelSize: 10; font.bold: true; color: theme.colors.muted || theme.foreground }
                                    Label { text: backend.repoSplitter || "—"; font.family: "monospace"; font.pixelSize: 11; color: theme.foreground }
                                }
                                ColumnLayout {
                                    Label { text: qsTr("BACKEND / FORMAT"); font.pixelSize: 10; font.bold: true; color: theme.colors.muted || theme.foreground }
                                    Label { text: (backend.repoStorageType || "—").toUpperCase() + " · v" + (backend.repoFormatVersion || "3"); font.family: "monospace"; font.pixelSize: 11; color: theme.foreground }
                                }
                            }
                        }
                    }
                }
            }

            // ===============================================================
            // Sub-Tab 3: Maintenance & Integrity Verification
            // ===============================================================
            Item {
                ScrollView {
                    anchors.fill: parent
                    contentWidth: availableWidth
                    clip: true

                    ColumnLayout {
                        width: parent.width
                        spacing: 14

                        // Maintenance Card
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: maintCol.implicitHeight + 28
                            radius: Math.min(8, Math.max(4, theme.radius))
                            color: theme.colors.lighter_background || theme.background
                            border.color: Qt.alpha(theme.colors.selection, 0.6)

                            ColumnLayout {
                                id: maintCol
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 10

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Repository Maintenance")
                                        font.bold: true
                                        font.pixelSize: theme.textSize + 2
                                        color: theme.foreground
                                    }
                                    Label {
                                        text: qsTr("Owner: %1").arg(backend.maintOwner || "—")
                                        font.family: "monospace"
                                        font.pixelSize: 11
                                        color: theme.colors.muted || theme.foreground
                                    }
                                }

                                GridLayout {
                                    Layout.fillWidth: true
                                    columns: page.width < 860 ? 1 : 2
                                    columnSpacing: 14
                                    rowSpacing: 10

                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: 74
                                        radius: 6
                                        color: Qt.alpha(theme.background, 0.5)
                                        border.color: Qt.alpha(theme.colors.selection, 0.45)

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Label { text: qsTr("Quick Maintenance"); font.bold: true; color: theme.foreground }
                                                Label { text: backend.maintQuickSummary; font.pixelSize: 11; color: theme.colors.muted || theme.foreground }
                                            }
                                            Button {
                                                text: qsTr("Run Quick")
                                                focusPolicy: Qt.NoFocus
                                                onClicked: backend.runMaintenance(false)
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: 74
                                        radius: 6
                                        color: Qt.alpha(theme.background, 0.5)
                                        border.color: Qt.alpha(theme.colors.selection, 0.45)

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Label { text: qsTr("Full Maintenance"); font.bold: true; color: theme.foreground }
                                                Label { text: backend.maintFullSummary; font.pixelSize: 11; color: theme.colors.muted || theme.foreground }
                                            }
                                            Button {
                                                text: qsTr("Run Full")
                                                focusPolicy: Qt.NoFocus
                                                onClicked: backend.runMaintenance(true)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Integrity Verification Card (0% metadata default + Cloud Egress Warning!)
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: verifyCol.implicitHeight + 28
                            radius: Math.min(8, Math.max(4, theme.radius))
                            color: theme.colors.lighter_background || theme.background
                            border.color: Qt.alpha(theme.colors.selection, 0.6)

                            ColumnLayout {
                                id: verifyCol
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 10

                                Label {
                                    text: qsTr("Verify Snapshot Integrity")
                                    font.bold: true
                                    font.pixelSize: theme.textSize + 2
                                    color: theme.foreground
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Defaults to 0% file download (metadata & index verification only) to avoid unexpected cloud download egress charges.")
                                    font.pixelSize: theme.textSize
                                    color: theme.colors.muted || theme.foreground
                                    wrapMode: Text.Wrap
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    Label {
                                        text: qsTr("Verify file data sample (%):")
                                        color: theme.foreground
                                    }

                                    SpinBox {
                                        objectName: "verifyPercentSpinBox"
                                        from: 0
                                        to: 100
                                        stepSize: 5
                                        value: backend.verifyPercent
                                        onValueModified: {
                                            backend.verifyPercent = value
                                            egressConfirmCheck.checked = false
                                        }
                                    }

                                    Item { Layout.fillWidth: true }

                                    Button {
                                        id: verifyBtn
                                        objectName: "verifyIntegrityButton"
                                        text: qsTr("Verify Integrity")
                                        highlighted: true
                                        enabled: backend.verifyPercent === 0 || !backend.isCloudRepo || egressConfirmCheck.checked
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.runVerifyIntegrity()
                                        contentItem: Label {
                                            text: verifyBtn.text
                                            font: verifyBtn.font
                                            color: verifyBtn.enabled ? theme.accentForeground : (theme.colors.muted || theme.foreground)
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }
                                }

                                BannerCard {
                                    objectName: "cloudEgressWarning"
                                    visible: backend.verifyPercent > 0 && backend.isCloudRepo
                                    Layout.fillWidth: true
                                    severity: "warning"
                                    title: qsTr("Cloud Egress Cost Warning")
                                    message: qsTr("Sampling %1% of file data will download blobs from %2 and may incur S3/cloud egress fees. Keep at 0% for free metadata-only checks.").arg(backend.verifyPercent).arg(backend.repoTargetLabel)
                                }

                                CheckBox {
                                    id: egressConfirmCheck
                                    objectName: "cloudEgressConfirmCheck"
                                    visible: backend.verifyPercent > 0 && backend.isCloudRepo
                                    text: qsTr("I acknowledge potential cloud download egress fees for this verification")
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
