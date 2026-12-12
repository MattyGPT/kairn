import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "restoreWizardDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    implicitWidth: Math.min(parent ? parent.width - 48 : 580, 580)
    title: qsTr("Safe Restore Wizard")
    Material.roundedScale: theme.radius
    standardButtons: Dialog.NoButton

    property bool showAdvanced: false

    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        border.width: 1
        radius: Math.min(10, Math.max(4, theme.radius))
    }
    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, theme.light ? 0.32 : 0.62)
    }

    onOpened: {
        showAdvanced = false
        destField.cursorPosition = 0
    }

    ColumnLayout {
        width: dlg.availableWidth
        implicitWidth: 532
        spacing: 12
        LayoutMirroring.enabled: translator.isRtl
        LayoutMirroring.childrenInherit: true

        // Completion Summary State
        ColumnLayout {
            visible: backend.restoreCompleted
            Layout.fillWidth: true
            spacing: 12

            BannerCard {
                Layout.fillWidth: true
                severity: "success"
                title: qsTr("Restore Completed")
                message: backend.restoreResultSummary
                codePath: backend.restoreCompletedPath
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Open Folder")
                    flat: true
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.openPathInFileManager(backend.restoreCompletedPath)
                }
                Button {
                    id: doneRestoreBtn
                    text: qsTr("Done")
                    highlighted: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: dlg.close()
                    contentItem: Label {
                        text: doneRestoreBtn.text
                        font: doneRestoreBtn.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }

        // Configuration State
        ColumnLayout {
            visible: !backend.restoreCompleted
            Layout.fillWidth: true
            spacing: 12

            // Source & Selection Summary
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: summaryCol.implicitHeight + 18
                radius: Math.min(6, Math.max(4, theme.radius))
                color: theme.colors.lighter_background || theme.background
                border.color: Qt.alpha(theme.colors.selection, 0.55)

                ColumnLayout {
                    id: summaryCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            LayoutMirroring.enabled: false
                            horizontalAlignment: Text.AlignLeft
                            text: backend.restoreSubpath.length > 0
                                  ? (backend.restoreSourceLabel + "/" + backend.restoreSubpath)
                                  : backend.restoreSourceLabel
                            font.family: "monospace"
                            font.bold: true
                            font.pixelSize: theme.textSize
                            color: theme.foreground
                            elide: Text.ElideMiddle
                        }
                        Label {
                            text: qsTr("%1 item(s) · %2").arg(backend.restoreItemCount).arg(backend.restoreEstimatedSizeText)
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            color: theme.colors.muted || theme.foreground
                        }
                    }

                    // Free-space pre-check bar
                    Label {
                        objectName: "restoreSpaceLabel"
                        Layout.fillWidth: true
                        text: backend.restoreSpaceSufficient
                              ? qsTr("Disk space OK: %1 available (need %2)").arg(backend.restoreAvailableSpaceText).arg(backend.restoreEstimatedSizeText)
                              : qsTr("Insufficient free space: %1 available, need %2").arg(backend.restoreAvailableSpaceText).arg(backend.restoreEstimatedSizeText)
                        font.pixelSize: Math.max(11, theme.textSize - 1)
                        color: backend.restoreSpaceSufficient
                               ? (theme.colors.green || "#9ece6a")
                               : (theme.colors.red || "#f7768e")
                    }
                }
            }

            // Destination Mode Radios (Default: Non-destructive isolated folder!)
            RadioButton {
                id: isolatedRadio
                objectName: "restoreIsolatedRadio"
                checked: !backend.restoreInPlace
                text: qsTr("Restore to a new isolated folder (Recommended)")
                onToggled: if (checked) backend.restoreInPlace = false
            }

            RowLayout {
                visible: !backend.restoreInPlace
                Layout.fillWidth: true
                Layout.leftMargin: 28
                spacing: 8

                TextField {
                    id: destField
                    objectName: "restoreDestinationField"
                    Layout.fillWidth: true
                    LayoutMirroring.enabled: false
                    horizontalAlignment: Text.AlignLeft
                    text: backend.restoreDestination
                    onTextEdited: backend.restoreDestination = text
                }

                Button {
                    text: qsTr("Browse…")
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.pickRestoreDestination()
                }
            }

            RadioButton {
                id: inPlaceRadio
                objectName: "restoreInPlaceRadio"
                checked: backend.restoreInPlace
                text: qsTr("Restore in-place to original location")
                onToggled: if (checked) backend.restoreInPlace = true
            }

            // In-Place conflict policy (defaults to skip-existing)
            ColumnLayout {
                visible: backend.restoreInPlace
                Layout.fillWidth: true
                Layout.leftMargin: 28
                spacing: 6

                CheckBox {
                    objectName: "restoreSkipExistingCheck"
                    checked: backend.restoreSkipExisting
                    text: qsTr("Skip existing files (non-destructive default)")
                    onToggled: backend.restoreSkipExisting = checked
                }

                CheckBox {
                    objectName: "restoreOverwriteCheck"
                    checked: backend.restoreOverwrite
                    text: qsTr("Overwrite existing files in-place")
                    onToggled: backend.restoreOverwrite = checked
                }

                // Explicit red/yellow warning + required confirmation checkbox + atomic write notice
                BannerCard {
                    visible: backend.restoreOverwrite
                    objectName: "restoreOverwriteWarning"
                    Layout.fillWidth: true
                    severity: "error"
                    title: qsTr("Destructive Overwrite Enabled")
                    message: qsTr("Existing files (%1 item(s), %2) will be replaced. Atomic writes (--write-files-atomically) are enforced automatically.").arg(backend.restoreItemCount).arg(backend.restoreEstimatedSizeText)
                }

                CheckBox {
                    visible: backend.restoreOverwrite
                    objectName: "restoreOverwriteConfirmCheck"
                    checked: backend.restoreOverwriteConfirmed
                    text: qsTr("I understand existing files will be overwritten atomically")
                    onToggled: backend.restoreOverwriteConfirmed = checked
                }
            }

            // Blocking Errors Banner (e.g. disk space or unconfirmed overwrite)
            BannerCard {
                visible: backend.restoreBlockingErrors.length > 0
                objectName: "restoreBlockerBanner"
                Layout.fillWidth: true
                severity: "warning"
                title: qsTr("Restore Blocked")
                message: backend.restoreBlockingErrors.join(" ")
            }

            // Collapsible Advanced Options
            Button {
                Layout.alignment: Qt.AlignLeft
                text: dlg.showAdvanced ? qsTr("▾ Hide Advanced Options") : qsTr("▸ Advanced Options (permissions, owners, threads)")
                flat: true
                focusPolicy: Qt.NoFocus
                onClicked: dlg.showAdvanced = !dlg.showAdvanced
            }

            GridLayout {
                visible: dlg.showAdvanced
                Layout.fillWidth: true
                Layout.leftMargin: 12
                columns: 2
                columnSpacing: 12
                rowSpacing: 4

                CheckBox {
                    checked: backend.restorePermissions
                    text: qsTr("Restore file permissions")
                    onToggled: backend.restorePermissions = checked
                }
                CheckBox {
                    checked: backend.restoreTimes
                    text: qsTr("Restore modification times")
                    onToggled: backend.restoreTimes = checked
                }
                CheckBox {
                    checked: backend.restoreOwners
                    text: backend.restoreNeedsRootForOwners
                          ? qsTr("Restore owners (root required)")
                          : qsTr("Restore owners")
                    onToggled: backend.restoreOwners = checked
                }
                CheckBox {
                    checked: backend.restoreSparseFiles
                    text: qsTr("Write sparse files")
                    onToggled: backend.restoreSparseFiles = checked
                }
                CheckBox {
                    checked: backend.restoreIgnorePermErrors
                    text: qsTr("Ignore permission errors")
                    onToggled: backend.restoreIgnorePermErrors = checked
                }
                RowLayout {
                    spacing: 8
                    Label {
                        text: qsTr("Parallel:")
                        color: theme.colors.muted || theme.foreground
                    }
                    SpinBox {
                        from: 1
                        to: 32
                        value: backend.restoreParallel
                        onValueModified: backend.restoreParallel = value
                    }
                }
            }

            // Footer Actions
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 8

                Item { Layout.fillWidth: true }

                Button {
                    text: qsTr("Cancel")
                    flat: true
                    focusPolicy: Qt.NoFocus
                    onClicked: dlg.close()
                }

                Button {
                    id: startRestoreBtn
                    objectName: "executeRestoreButton"
                    text: qsTr("Start Restore")
                    highlighted: true
                    enabled: backend.restoreAllowed
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: backend.executeRestore()
                    contentItem: Label {
                        text: startRestoreBtn.text
                        font: startRestoreBtn.font
                        color: startRestoreBtn.enabled ? theme.accentForeground : (theme.colors.muted || theme.foreground)
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }
}
