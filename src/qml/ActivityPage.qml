import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: page

    function focusLogSearch() {
        logSearchField.forceActiveFocus()
    }

    readonly property bool narrow: width < 820

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        // -------------------------------------------------------------------
        // 1. Pinned Live Job Progress Card (when a job is active)
        // -------------------------------------------------------------------
        Rectangle {
            objectName: "liveJobCard"
            visible: backend.jobActive
            Layout.fillWidth: true
            implicitHeight: jobCol.implicitHeight + 24
            radius: Math.min(8, Math.max(4, theme.radius))
            color: Qt.alpha(theme.colors.blue || "#7aa2f7", theme.light ? 0.10 : 0.15)
            border.color: Qt.alpha(theme.colors.blue || "#7aa2f7", 0.55)

            ColumnLayout {
                id: jobCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        text: backend.jobTitle + (backend.jobPercent >= 0 ? (" · " + Math.round(backend.jobPercent * 100) + "%") : "")
                        font.pixelSize: theme.textSize + 2
                        font.bold: true
                        color: theme.foreground
                    }

                    Label {
                        visible: backend.jobThroughputText.length > 0
                        text: backend.jobThroughputText
                        font.family: "monospace"
                        font.bold: true
                        color: theme.colors.blue || "#7aa2f7"
                    }

                    Button {
                        objectName: "cancelJobButton"
                        text: qsTr("Cancel")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.cancelActiveJob()
                    }
                }

                ProgressBar {
                    Layout.fillWidth: true
                    value: Math.max(0, backend.jobPercent)
                    indeterminate: backend.jobPercent < 0
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Label {
                        Layout.fillWidth: true
                        LayoutMirroring.enabled: false
                        horizontalAlignment: Text.AlignLeft
                        text: backend.jobCurrentPath || backend.jobMessage
                        font.family: "monospace"
                        font.pixelSize: Math.max(11, theme.textSize - 1)
                        color: theme.colors.dark_foreground || theme.foreground
                        elide: Text.ElideMiddle
                    }

                    Label {
                        text: backend.jobProgressText
                        font.pixelSize: Math.max(11, theme.textSize - 1)
                        color: theme.colors.muted || theme.foreground
                    }
                }
            }
        }

        // -------------------------------------------------------------------
        // 2. Failure Diagnostics Banner (auto-shown on failure)
        // -------------------------------------------------------------------
        BannerCard {
            objectName: "failureDiagnosticsBanner"
            visible: backend.hasDiagnosticIssue
            Layout.fillWidth: true
            severity: "error"
            title: backend.diagnosticTitle
            message: backend.diagnosticSummary + (backend.diagnosticRemediation.length > 0 ? (" " + backend.diagnosticRemediation) : "")
            codePath: backend.diagnosticOffendingPath
            primaryText: qsTr("Copy Report")
            secondaryText: qsTr("Export Redacted…")
            onPrimaryClicked: backend.copyDiagnosticToClipboard()
            onSecondaryClicked: backend.requestExportDiagnostics()
        }

        // -------------------------------------------------------------------
        // 3. Split Run History (Left) + Filterable Monospace Log Viewer (Right)
        // -------------------------------------------------------------------
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: page.narrow ? 1 : 2
            columnSpacing: 12
            rowSpacing: 12

            // Left: Chronological Run History
            Rectangle {
                Layout.preferredWidth: page.narrow ? -1 : 310
                Layout.fillWidth: page.narrow
                Layout.fillHeight: !page.narrow
                Layout.preferredHeight: page.narrow ? 210 : -1
                radius: Math.min(8, Math.max(4, theme.radius))
                color: theme.colors.lighter_background || theme.background
                border.color: Qt.alpha(theme.colors.selection, 0.6)

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    Label {
                        text: qsTr("BACKUP RUN HISTORY (%1)").arg(backend.backupRunModel.count)
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }

                    ListView {
                        id: runsList
                        objectName: "activityRunsList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 6
                        model: backend.backupRunModel

                        delegate: Rectangle {
                            id: rItem
                            required property int index
                            required property string startTimeText
                            required property string durationText
                            required property string trigger
                            required property string outcome
                            required property string summary
                            required property string bytesText

                            readonly property bool selected: backend.selectedRunIndex === index
                            readonly property color badgeColor: {
                                if (outcome === "failed") return theme.colors.red || "#f7768e"
                                if (outcome === "warning") return theme.colors.yellow || "#e0af68"
                                if (outcome === "success_nas_offline") return theme.colors.blue || "#7aa2f7"
                                return theme.colors.green || "#9ece6a"
                            }
                            readonly property string outcomeLabel: {
                                if (outcome === "failed") return qsTr("Failed")
                                if (outcome === "warning") return qsTr("Warning")
                                if (outcome === "success_nas_offline") return qsTr("NAS Offline")
                                return qsTr("Success")
                            }

                            width: ListView.view.width
                            implicitHeight: rCol.implicitHeight + 14
                            radius: Math.min(6, Math.max(4, theme.radius))
                            color: selected ? Qt.alpha(theme.accent, theme.light ? 0.16 : 0.20)
                                            : Qt.alpha(theme.background, 0.45)
                            border.color: selected ? theme.accent : Qt.alpha(theme.colors.selection, 0.45)

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.selectedRunIndex = rItem.index
                            }

                            ColumnLayout {
                                id: rCol
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 4

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6

                                    Label {
                                        Layout.fillWidth: true
                                        text: rItem.startTimeText
                                        font.bold: true
                                        font.pixelSize: Math.max(11, theme.textSize - 1)
                                        color: theme.foreground
                                    }

                                    Rectangle {
                                        implicitWidth: outLbl.implicitWidth + 10
                                        implicitHeight: 18
                                        radius: 9
                                        color: Qt.alpha(rItem.badgeColor, 0.2)
                                        Label {
                                            id: outLbl
                                            anchors.centerIn: parent
                                            text: rItem.outcomeLabel
                                            font.pixelSize: 9
                                            font.bold: true
                                            color: rItem.badgeColor
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: rItem.summary
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    color: theme.colors.dark_foreground || theme.foreground
                                    elide: Text.ElideRight
                                }

                                Label {
                                    text: rItem.trigger + " · " + rItem.durationText + " · " + rItem.bytesText
                                    font.pixelSize: 10
                                    color: theme.colors.muted || theme.foreground
                                }
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: runsList.count === 0
                            text: qsTr("No runs recorded")
                            color: theme.colors.muted || theme.foreground
                        }
                    }
                }
            }

            // Right: Monospace Filterable Log Viewer
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Math.min(8, Math.max(4, theme.radius))
                color: theme.colors.lighter_background || theme.background
                border.color: Qt.alpha(theme.colors.selection, 0.6)

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    // Header & Metadata
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: backend.selectedRunTitle
                            font.bold: true
                            font.pixelSize: theme.textSize + 1
                            color: theme.foreground
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: backend.selectedRunMeta
                            font.pixelSize: Math.max(10, theme.textSize - 1)
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideRight
                        }
                    }

                    // Filter Pills + Search + Copy / Export
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Repeater {
                            model: [
                                { id: "all", label: qsTr("All") },
                                { id: "warnings", label: qsTr("Warnings") },
                                { id: "errors", label: qsTr("Errors") }
                            ]
                            delegate: Button {
                                id: fltBtn
                                required property var modelData
                                objectName: "logFilter_" + modelData.id
                                readonly property bool sel: backend.logFilterLevel === modelData.id
                                text: modelData.label
                                highlighted: sel
                                flat: !sel
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.logFilterLevel = modelData.id
                                contentItem: Label {
                                    text: fltBtn.text
                                    font: fltBtn.font
                                    color: fltBtn.sel ? theme.accentForeground : theme.foreground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }

                        TextField {
                            id: logSearchField
                            objectName: "logSearchField"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Search logs (/)")
                            text: backend.logSearchQuery
                            onTextChanged: backend.logSearchQuery = text
                        }

                        Button {
                            text: qsTr("Copy")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.copyLogsToClipboard()
                        }

                        Button {
                            text: qsTr("Export…")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.requestExportDiagnostics()
                        }
                    }

                    // Monospace LTR Log Lines
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: Math.min(6, Math.max(4, theme.radius))
                        color: theme.background
                        border.color: Qt.alpha(theme.colors.selection, 0.5)

                        ListView {
                            id: logList
                            objectName: "logViewerList"
                            anchors.fill: parent
                            anchors.margins: 8
                            clip: true
                            spacing: 2
                            LayoutMirroring.enabled: false
                            model: backend.logLineModel

                            delegate: RowLayout {
                                id: logRow
                                required property int lineNumber
                                required property string text
                                required property string level

                                width: ListView.view.width
                                LayoutMirroring.enabled: false
                                spacing: 10

                                Label {
                                    Layout.preferredWidth: 28
                                    horizontalAlignment: Text.AlignRight
                                    text: String(logRow.lineNumber)
                                    font.family: "monospace"
                                    font.pixelSize: Math.max(10, theme.textSize - 2)
                                    color: theme.colors.muted || theme.foreground
                                }

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: logRow.text
                                    font.family: "monospace"
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    wrapMode: Text.WrapAnywhere
                                    color: {
                                        if (logRow.level === "error") return theme.colors.red || "#f7768e"
                                        if (logRow.level === "warning") return theme.colors.yellow || "#e0af68"
                                        return theme.foreground
                                    }
                                }
                            }

                            Label {
                                anchors.centerIn: parent
                                visible: logList.count === 0
                                text: qsTr("No matching log lines")
                                color: theme.colors.muted || theme.foreground
                            }
                        }
                    }
                }
            }
        }
    }
}
