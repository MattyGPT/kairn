import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "estimateDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    title: qsTr("Dry-Run Backup Estimate")
    Material.roundedScale: theme.radius
    standardButtons: Dialog.NoButton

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
        implicitWidth: 480
        spacing: 12
        LayoutMirroring.enabled: translator.isRtl
        LayoutMirroring.childrenInherit: true

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: pathLbl.implicitHeight + 14
            radius: Math.min(6, Math.max(4, theme.radius))
            color: theme.colors.lighter_background || theme.background
            border.color: Qt.alpha(theme.colors.selection, 0.55)

            Label {
                id: pathLbl
                anchors.fill: parent
                anchors.margins: 8
                LayoutMirroring.enabled: false
                horizontalAlignment: Text.AlignLeft
                text: backend.estimatePath
                font.family: "monospace"
                font.bold: true
                color: theme.foreground
                elide: Text.ElideMiddle
            }
        }

        ProgressBar {
            visible: backend.estimating
            Layout.fillWidth: true
            indeterminate: true
        }

        GridLayout {
            visible: !backend.estimating
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 12
            rowSpacing: 10

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 68
                radius: Math.min(6, Math.max(4, theme.radius))
                color: theme.colors.lighter_background || theme.background
                border.color: Qt.alpha(theme.colors.selection, 0.5)

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 2
                    Label {
                        text: qsTr("INCLUDED")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                    Label {
                        text: backend.estimateIncludedSizeText
                        font.pixelSize: 18
                        font.bold: true
                        color: theme.foreground
                    }
                    Label {
                        text: qsTr("%1 files").arg(backend.estimateIncludedFiles)
                        font.pixelSize: 11
                        color: theme.colors.muted || theme.foreground
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 68
                radius: Math.min(6, Math.max(4, theme.radius))
                color: theme.colors.lighter_background || theme.background
                border.color: Qt.alpha(theme.colors.selection, 0.5)

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 2
                    Label {
                        text: qsTr("EXCLUDED BY RULES")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                    Label {
                        text: backend.estimateExcludedSizeText
                        font.pixelSize: 18
                        font.bold: true
                        color: theme.colors.green || "#9ece6a"
                    }
                    Label {
                        text: qsTr("%1 files skipped").arg(backend.estimateExcludedFiles)
                        font.pixelSize: 11
                        color: theme.colors.muted || theme.foreground
                    }
                }
            }
        }

        Label {
            visible: !backend.estimating && backend.estimateUploadTime.length > 0
            Layout.fillWidth: true
            text: qsTr("Estimated initial upload: %1").arg(backend.estimateUploadTime)
            font.pixelSize: theme.textSize
            color: theme.colors.dark_foreground || theme.foreground
        }

        ColumnLayout {
            visible: !backend.estimating && backend.estimateSampleExcluded.length > 0
            Layout.fillWidth: true
            spacing: 4

            Label {
                text: qsTr("Sample ignored patterns:")
                font.pixelSize: 11
                font.bold: true
                color: theme.colors.muted || theme.foreground
            }

            Repeater {
                model: backend.estimateSampleExcluded
                delegate: Label {
                    required property string modelData
                    Layout.fillWidth: true
                    LayoutMirroring.enabled: false
                    horizontalAlignment: Text.AlignLeft
                    text: "• " + modelData
                    font.family: "monospace"
                    font.pixelSize: 11
                    color: theme.colors.muted || theme.foreground
                }
            }
        }

        CheckBox {
            visible: backend.estimateIsPendingAdd && backend.estimateIsNetwork
            checked: backend.estimateSkipOffline
            text: qsTr("Network/removable mount detected — skip safely when offline")
            onToggled: backend.estimateSkipOffline = checked
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 8

            Item { Layout.fillWidth: true }

            Button {
                text: backend.estimateIsPendingAdd ? qsTr("Cancel") : qsTr("Close")
                flat: true
                focusPolicy: Qt.NoFocus
                onClicked: dlg.close()
            }

            Button {
                id: confirmAddBtn
                objectName: "confirmEstimateAddButton"
                visible: backend.estimateIsPendingAdd && !backend.estimating
                text: qsTr("Stage Folder for Backup")
                highlighted: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: {
                    backend.confirmEstimatedAdd()
                    dlg.close()
                }
                contentItem: Label {
                    text: confirmAddBtn.text
                    font: confirmAddBtn.font
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
