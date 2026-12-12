import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "qml"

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
    readonly property bool compactRail: width < 920
    property int page: backend.initialPage
    property bool allowCloseWithJob: false

    // Single-key shortcuts are disabled while any text input has active focus
    // OR while a modal dialog/popup is open.
    readonly property bool textInputFocused: {
        var f = activeFocusItem
        if (!f) return false
        return (f instanceof TextInput) || (f instanceof TextEdit)
    }
    readonly property bool modalOpen: helpPopup.opened || profileDialog.opened
                                      || restoreWizardDialog.opened || estimateDialog.opened
                                      || diffDialog.opened || closeConfirmDialog.opened
    readonly property bool singleKeyAllowed: !textInputFocused && !modalOpen

    onClosing: function(close) {
        if (backend.jobActive && !win.allowCloseWithJob) {
            close.accepted = false
            closeConfirmDialog.open()
        }
    }

    Component.onCompleted: {
        if (backend.initialDialog === "restore") {
            backend.prepareRestoreForSelection()
            restoreWizardDialog.open()
        } else if (backend.initialDialog === "estimate") {
            estimateDialog.open()
        } else if (backend.initialDialog === "profile") {
            profileDialog.open()
        } else if (backend.initialDialog === "shortcuts") {
            helpPopup.open()
        } else if (backend.initialDialog === "preview") {
            backend.previewEntry("Alpine-Sunrise-2026.png", "kobj105", 1840000)
        }
    }

    Connections {
        target: backend
        function onOpenRestoreDialogRequested() {
            restoreWizardDialog.open()
        }
        function onOpenEstimateDialogRequested() {
            estimateDialog.open()
        }
        function onOpenDiffDialogRequested() {
            diffDialog.open()
        }
    }

    // -----------------------------------------------------------------------
    // Window-Scoped Keyboard Shortcuts
    // -----------------------------------------------------------------------
    Shortcut { sequence: "1"; enabled: win.singleKeyAllowed; onActivated: win.page = 0 }
    Shortcut { sequence: "2"; enabled: win.singleKeyAllowed; onActivated: win.page = 1 }
    Shortcut { sequence: "3"; enabled: win.singleKeyAllowed; onActivated: win.page = 2 }
    Shortcut { sequence: "4"; enabled: win.singleKeyAllowed; onActivated: win.page = 3 }
    Shortcut { sequence: "5"; enabled: win.singleKeyAllowed; onActivated: win.page = 4 }

    Shortcut { sequence: "B"; enabled: win.singleKeyAllowed && win.page === 0; onActivated: backend.startBackupNow() }
    Shortcut { sequence: "Space"; enabled: win.singleKeyAllowed && win.page === 0; onActivated: backend.startBackupNow() }
    Shortcut { sequence: "U"; enabled: win.singleKeyAllowed; onActivated: backend.toggleUnlock() }
    Shortcut { sequence: "R"; enabled: win.singleKeyAllowed; onActivated: backend.refresh() }
    Shortcut {
        sequence: "/"
        enabled: win.singleKeyAllowed && (win.page === 1 || win.page === 4)
        onActivated: {
            if (win.page === 1) snapshotsPage.focusSearch()
            else if (win.page === 4) activityPage.focusLogSearch()
        }
    }
    Shortcut {
        sequence: "V"
        enabled: win.singleKeyAllowed && win.page === 1
        onActivated: snapshotsPage.toggleVersionDrawer()
    }
    Shortcut {
        sequence: "Ctrl+Shift+R"
        enabled: !win.modalOpen && (!backend.isSystemProfile || backend.unlocked)
        onActivated: {
            backend.prepareRestoreForSelection()
            restoreWizardDialog.open()
        }
    }
    Shortcut {
        sequence: "Ctrl+P"
        enabled: !win.modalOpen
        onActivated: profileDialog.open()
    }
    Shortcut {
        sequence: "?"
        enabled: !win.textInputFocused
        onActivated: helpPopup.opened ? helpPopup.close() : helpPopup.open()
    }
    Shortcut {
        sequence: "F1"
        enabled: !win.textInputFocused
        onActivated: helpPopup.opened ? helpPopup.close() : helpPopup.open()
    }
    Shortcut {
        sequence: "Escape"
        enabled: true
        onActivated: {
            if (helpPopup.opened) helpPopup.close()
            else if (restoreWizardDialog.opened) restoreWizardDialog.close()
            else if (estimateDialog.opened) estimateDialog.close()
            else if (profileDialog.opened) profileDialog.close()
            else if (diffDialog.opened) diffDialog.close()
            else if (closeConfirmDialog.opened) closeConfirmDialog.close()
            else if (win.textInputFocused && activeFocusItem) activeFocusItem.focus = false
            else if (backend.versionDrawerOpen || backend.previewOpen) {
                backend.versionDrawerOpen = false
                backend.previewOpen = false
            }
        }
    }
    Shortcut { sequence: "Q"; enabled: win.singleKeyAllowed; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+Q"; enabled: true; onActivated: win.close() }

    // -----------------------------------------------------------------------
    // Main Two-Pane Shell (Left NavRail + StackLayout bound to win.page)
    // -----------------------------------------------------------------------
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            NavRail {
                id: navRail
                objectName: "navRail"
                Layout.preferredWidth: win.compactRail ? 60 : 216
                Layout.fillHeight: true
                currentPage: win.page
                compact: win.compactRail
                onPageSelected: function(idx) { win.page = idx }
                onProfileSwitcherRequested: profileDialog.open()
                onShortcutsRequested: helpPopup.open()
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Subtle Top Toast Notification Bar
                Rectangle {
                    visible: backend.toastMessage.length > 0
                    Layout.fillWidth: true
                    implicitHeight: toastRow.implicitHeight + 14
                    color: {
                        if (backend.toastSeverity === "error") return Qt.alpha(theme.colors.red || "#f7768e", 0.18)
                        if (backend.toastSeverity === "warning") return Qt.alpha(theme.colors.yellow || "#e0af68", 0.18)
                        if (backend.toastSeverity === "success") return Qt.alpha(theme.colors.green || "#9ece6a", 0.16)
                        return Qt.alpha(theme.colors.blue || "#7aa2f7", 0.14)
                    }

                    RowLayout {
                        id: toastRow
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 12
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        spacing: 10

                        Label {
                            Layout.fillWidth: true
                            text: backend.toastMessage
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            color: theme.foreground
                            elide: Text.ElideRight
                        }

                        Button {
                            text: "✕"
                            flat: true
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.dismissToast()
                        }
                    }
                }

                // 5 Primary Views bound to single win.page property
                StackLayout {
                    id: stack
                    objectName: "pageStack"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: win.page

                    OverviewPage {
                        id: overviewPage
                        onOpenActivityRequested: function(runIndex) {
                            backend.selectedRunIndex = runIndex
                            win.page = 4
                        }
                        onOpenSourcesRequested: win.page = 2
                        onOpenSnapshotsRequested: win.page = 1
                    }

                    SnapshotsPage {
                        id: snapshotsPage
                        onOpenRestoreRequested: restoreWizardDialog.open()
                    }

                    SourcesPage {
                        id: sourcesPage
                        onOpenEstimateRequested: estimateDialog.open()
                    }

                    PoliciesStoragePage {
                        id: policiesPage
                        onOpenEstimateRequested: estimateDialog.open()
                    }

                    ActivityPage {
                        id: activityPage
                    }
                }
            }
        }
    }

    // -----------------------------------------------------------------------
    // Modals & Overlays
    // -----------------------------------------------------------------------
    ShortcutsOverlay {
        id: helpPopup
    }

    ProfileDialog {
        id: profileDialog
    }

    RestoreWizardDialog {
        id: restoreWizardDialog
    }

    EstimateDialog {
        id: estimateDialog
    }

    // Snapshot Diff Preview Dialog
    Dialog {
        id: diffDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        title: backend.diffTitle || qsTr("Snapshot Differences")
        Material.roundedScale: theme.radius
        standardButtons: Dialog.Close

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
            implicitWidth: 500
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: backend.diffSummary
                font.bold: true
                color: theme.foreground
                wrapMode: Text.Wrap
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 200
                radius: 6
                color: theme.colors.lighter_background || theme.background
                border.color: Qt.alpha(theme.colors.selection, 0.55)

                ListView {
                    anchors.fill: parent
                    anchors.margins: 8
                    clip: true
                    LayoutMirroring.enabled: false
                    model: backend.diffLines
                    delegate: Label {
                        required property string modelData
                        width: ListView.view.width
                        text: modelData
                        font.family: "monospace"
                        font.pixelSize: Math.max(11, theme.textSize - 1)
                        color: modelData.startsWith("A")
                               ? (theme.colors.green || "#9ece6a")
                               : (modelData.startsWith("D")
                                  ? (theme.colors.red || "#f7768e")
                                  : theme.foreground)
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    // Active-Job Close Confirmation Dialog
    Dialog {
        id: closeConfirmDialog
        objectName: "closeConfirmDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Background Task Running")
        Material.roundedScale: theme.radius
        standardButtons: Dialog.NoButton

        background: Rectangle {
            color: theme.background
            border.color: theme.colors.yellow || "#e0af68"
            border.width: 1
            radius: Math.min(10, Math.max(4, theme.radius))
        }
        Overlay.modal: Rectangle {
            color: Qt.rgba(0, 0, 0, theme.light ? 0.32 : 0.62)
        }

        ColumnLayout {
            implicitWidth: 440
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: qsTr("%1 is currently active. Choose whether to stay open, cancel the task, or quit while letting the systemd/helper task continue.").arg(backend.jobTitle)
                wrapMode: Text.Wrap
                color: theme.foreground
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Stay Open")
                    flat: true
                    focusPolicy: Qt.NoFocus
                    onClicked: closeConfirmDialog.close()
                }
                Button {
                    text: qsTr("Cancel Task & Quit")
                    flat: true
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        backend.cancelActiveJob()
                        win.allowCloseWithJob = true
                        closeConfirmDialog.close()
                        win.close()
                    }
                }
                Button {
                    id: keepRunningBtn
                    text: qsTr("Keep Running in Background")
                    highlighted: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: {
                        win.allowCloseWithJob = true
                        closeConfirmDialog.close()
                        win.close()
                    }
                    contentItem: Label {
                        text: keepRunningBtn.text
                        font: keepRunningBtn.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }
}
