import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: page

    signal openRestoreRequested()

    function focusSearch() {
        searchField.forceActiveFocus()
    }

    function toggleVersionDrawer() {
        if (backend.versionDrawerOpen) {
            backend.versionDrawerOpen = false
        } else {
            const cur = fileList.currentIndex >= 0 ? backend.dirEntryModel.get(fileList.currentIndex) : null
            const target = (cur && cur.fullPath) ? cur.fullPath : backend.currentBrowsePath
            backend.openVersionHistory(target)
        }
    }

    // Centered Unlock Card when system repo is locked
    Rectangle {
        visible: backend.isSystemProfile && !backend.unlocked
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 440)
        implicitHeight: lockedCol.implicitHeight + 40
        radius: Math.min(10, Math.max(4, theme.radius))
        color: theme.colors.lighter_background || theme.background
        border.color: Qt.alpha(theme.colors.selection, 0.7)

        ColumnLayout {
            id: lockedCol
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Unlock Repository to Browse Snapshots")
                font.pixelSize: theme.textSize + 4
                font.bold: true
                color: theme.foreground
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Snapshot timelines, file browsing, Time Machine version history, and safe restore require an unlocked session.")
                font.pixelSize: theme.textSize
                color: theme.colors.muted || theme.foreground
                wrapMode: Text.Wrap
            }

            Button {
                id: unlockSnapBtn
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Unlock Repository (U)")
                highlighted: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: backend.unlockRepository()
                contentItem: Label {
                    text: unlockSnapBtn.text
                    font: unlockSnapBtn.font
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    // 3-Pane Master-Detail Explorer (when unlocked)
    RowLayout {
        visible: !backend.isSystemProfile || backend.unlocked
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        // -------------------------------------------------------------------
        // Left Pane (260px): Source Filter + Snapshot Timeline
        // -------------------------------------------------------------------
        Rectangle {
            Layout.preferredWidth: page.width < 920 ? 220 : 264
            Layout.fillHeight: true
            radius: Math.min(8, Math.max(4, theme.radius))
            color: theme.colors.lighter_background || theme.background
            border.color: Qt.alpha(theme.colors.selection, 0.6)

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                Label {
                    text: qsTr("SNAPSHOTS")
                    font.pixelSize: 10
                    font.bold: true
                    color: theme.colors.muted || theme.foreground
                }

                ComboBox {
                    id: sourceCombo
                    objectName: "snapshotSourceFilter"
                    Layout.fillWidth: true
                    model: backend.snapshotSources
                    currentIndex: Math.max(0, backend.snapshotSources.indexOf(backend.selectedSourceFilter))
                    displayText: currentText === "all" ? qsTr("All Sources") : currentText
                    onActivated: backend.selectedSourceFilter = currentText
                }

                ListView {
                    id: snapList
                    objectName: "snapshotTimelineList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 6
                    model: backend.snapshotModel

                    delegate: Rectangle {
                        id: snapItem
                        required property int index
                        required property string id
                        required property string sourceLabel
                        required property string sourcePath
                        required property string startTimeText
                        required property string dateGroup
                        required property string sizeText
                        required property string deltaText
                        required property bool isLatest
                        required property bool isPinned
                        required property bool incomplete
                        required property var retentionReasons

                        readonly property bool selected: backend.selectedSnapshotId === id

                        width: ListView.view.width
                        implicitHeight: snapItemCol.implicitHeight + 14
                        radius: Math.min(6, Math.max(4, theme.radius))
                        color: selected ? Qt.alpha(theme.accent, theme.light ? 0.16 : 0.20)
                                        : (snapHover.hovered ? Qt.alpha(theme.colors.selection, 0.4) : Qt.alpha(theme.background, 0.4))
                        border.color: selected ? theme.accent : Qt.alpha(theme.colors.selection, 0.45)

                        HoverHandler { id: snapHover }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.selectSnapshot(snapItem.id)
                        }

                        ColumnLayout {
                            id: snapItemCol
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Label {
                                    Layout.fillWidth: true
                                    text: snapItem.startTimeText
                                    font.bold: true
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    color: theme.foreground
                                    elide: Text.ElideRight
                                }

                                Label {
                                    text: snapItem.dateGroup
                                    font.pixelSize: 10
                                    color: theme.colors.muted || theme.foreground
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                LayoutMirroring.enabled: false
                                horizontalAlignment: Text.AlignLeft
                                text: snapItem.sourcePath
                                font.family: "monospace"
                                font.pixelSize: Math.max(10, theme.textSize - 2)
                                color: theme.colors.dark_foreground || theme.foreground
                                elide: Text.ElideMiddle
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 4

                                Rectangle {
                                    visible: snapItem.isLatest
                                    implicitWidth: latestLbl.implicitWidth + 8
                                    implicitHeight: 16
                                    radius: 3
                                    color: Qt.alpha(theme.colors.green || "#9ece6a", 0.2)
                                    Label {
                                        id: latestLbl
                                        anchors.centerIn: parent
                                        text: qsTr("Latest")
                                        font.pixelSize: 9
                                        font.bold: true
                                        color: theme.colors.green || "#9ece6a"
                                    }
                                }

                                Rectangle {
                                    visible: snapItem.isPinned
                                    implicitWidth: pinLbl.implicitWidth + 8
                                    implicitHeight: 16
                                    radius: 3
                                    color: Qt.alpha(theme.accent, 0.22)
                                    Label {
                                        id: pinLbl
                                        anchors.centerIn: parent
                                        text: qsTr("Pinned")
                                        font.pixelSize: 9
                                        font.bold: true
                                        color: theme.accent
                                    }
                                }

                                Rectangle {
                                    visible: snapItem.incomplete
                                    implicitWidth: incLbl.implicitWidth + 8
                                    implicitHeight: 16
                                    radius: 3
                                    color: Qt.alpha(theme.colors.yellow || "#e0af68", 0.22)
                                    Label {
                                        id: incLbl
                                        anchors.centerIn: parent
                                        text: qsTr("Incomplete")
                                        font.pixelSize: 9
                                        font.bold: true
                                        color: theme.colors.yellow || "#e0af68"
                                    }
                                }

                                Label {
                                    text: snapItem.sizeText + " (" + snapItem.deltaText + ")"
                                    font.pixelSize: 10
                                    color: theme.colors.muted || theme.foreground
                                }
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: snapList.count === 0
                        text: qsTr("No snapshots found")
                        color: theme.colors.muted || theme.foreground
                    }
                }

                // Snapshot Action Buttons
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 6
                    rowSpacing: 6

                    Button {
                        id: pinSnapBtn
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        text: backend.selectedSnapshotPinned ? qsTr("Unpin") : qsTr("Pin")
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.togglePinSelectedSnapshot()
                        background: Rectangle {
                            radius: Math.min(6, Math.max(4, theme.radius))
                            color: pinSnapBtn.hovered ? Qt.alpha(theme.colors.selection, 0.55) : Qt.alpha(theme.background, 0.55)
                            border.color: Qt.alpha(theme.colors.selection, 0.7)
                            border.width: 1
                        }
                        contentItem: Label {
                            text: pinSnapBtn.text
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            font.bold: true
                            color: theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    Button {
                        id: diffSnapBtn
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        text: qsTr("Diff Prev")
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.diffSelectedSnapshotVsPrevious()
                        background: Rectangle {
                            radius: Math.min(6, Math.max(4, theme.radius))
                            color: diffSnapBtn.hovered ? Qt.alpha(theme.colors.selection, 0.55) : Qt.alpha(theme.background, 0.55)
                            border.color: Qt.alpha(theme.colors.selection, 0.7)
                            border.width: 1
                        }
                        contentItem: Label {
                            text: diffSnapBtn.text
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            font.bold: true
                            color: theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    Button {
                        id: mountSnapBtn
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        text: qsTr("Mount FUSE")
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.mountSelectedSnapshot()
                        background: Rectangle {
                            radius: Math.min(6, Math.max(4, theme.radius))
                            color: mountSnapBtn.hovered ? Qt.alpha(theme.colors.selection, 0.55) : Qt.alpha(theme.background, 0.55)
                            border.color: Qt.alpha(theme.colors.selection, 0.7)
                            border.width: 1
                        }
                        contentItem: Label {
                            text: mountSnapBtn.text
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            font.bold: true
                            color: theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    Button {
                        id: delSnapBtn
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        text: qsTr("Delete…")
                        focusPolicy: Qt.NoFocus
                        onClicked: deleteConfirmDialog.open()
                        background: Rectangle {
                            radius: Math.min(6, Math.max(4, theme.radius))
                            color: delSnapBtn.hovered
                                   ? Qt.alpha(theme.colors.red || "#f7768e", 0.24)
                                   : Qt.alpha(theme.colors.red || "#f7768e", 0.12)
                            border.color: Qt.alpha(theme.colors.red || "#f7768e", 0.55)
                            border.width: 1
                        }
                        contentItem: Label {
                            text: delSnapBtn.text
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            font.bold: true
                            color: theme.colors.red || "#f7768e"
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }

        // -------------------------------------------------------------------
        // Center Pane (fillWidth): Breadcrumbs + Search + Virtualized File Tree
        // -------------------------------------------------------------------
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

                // Active FUSE Mount Banner
                BannerCard {
                    visible: backend.activeMountPoint.length > 0
                    Layout.fillWidth: true
                    severity: "success"
                    title: qsTr("Snapshot mounted read-only")
                    codePath: backend.activeMountPoint
                    primaryText: qsTr("Open Folder")
                    secondaryText: qsTr("Unmount")
                    onPrimaryClicked: backend.openPathInFileManager(backend.activeMountPoint)
                    onSecondaryClicked: backend.unmountActiveMount()
                }

                // Breadcrumbs + Filter Bar
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Button {
                        text: "↑"
                        enabled: backend.currentBrowsePath.length > 0
                        flat: true
                        focusPolicy: Qt.NoFocus
                        Layout.preferredWidth: 34
                        onClicked: backend.browseUp()
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        LayoutMirroring.enabled: false
                        spacing: 4

                        Repeater {
                            model: backend.breadcrumbs
                            delegate: RowLayout {
                                required property int index
                                required property var modelData
                                spacing: 4

                                Label {
                                    visible: index > 0
                                    text: "/"
                                    color: theme.colors.muted || theme.foreground
                                }

                                Button {
                                    text: modelData.label
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    font.family: "monospace"
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    onClicked: backend.browseInto(modelData.path)
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }

                    TextField {
                        id: searchField
                        objectName: "snapshotSearchField"
                        Layout.preferredWidth: 200
                        placeholderText: qsTr("Filter files (/)")
                        text: backend.browseFilter
                        onTextChanged: backend.browseFilter = text
                    }
                }

                // Table Column Header
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    spacing: 8

                    Item { Layout.preferredWidth: 28 }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("NAME")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                    Label {
                        Layout.preferredWidth: 82
                        horizontalAlignment: Text.AlignRight
                        text: qsTr("SIZE")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                    Label {
                        Layout.preferredWidth: 122
                        horizontalAlignment: Text.AlignRight
                        text: qsTr("MODIFIED")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                    Label {
                        visible: page.width > 1020
                        Layout.preferredWidth: 84
                        horizontalAlignment: Text.AlignRight
                        text: qsTr("MODE")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Qt.alpha(theme.colors.selection, 0.5)
                }

                // Virtualized Directory Listing
                ListView {
                    id: fileList
                    objectName: "fileBrowserList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 2
                    model: backend.dirEntryModel

                    delegate: Rectangle {
                        id: entryRow
                        required property int index
                        required property string name
                        required property string fullPath
                        required property string objectId
                        required property bool isDir
                        required property string sizeText
                        required property string modTimeText
                        required property string permissions
                        required property bool checked

                        width: ListView.view.width
                        height: 36
                        radius: Math.min(4, theme.radius)
                        color: ListView.isCurrentItem
                               ? Qt.alpha(theme.colors.selection, 0.65)
                               : (entryHover.hovered ? Qt.alpha(theme.colors.selection, 0.3) : "transparent")

                        HoverHandler { id: entryHover }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: fileList.currentIndex = entryRow.index
                            onDoubleClicked: {
                                if (entryRow.isDir)
                                    backend.browseInto(entryRow.fullPath, entryRow.objectId)
                                else
                                    backend.previewEntry(entryRow.fullPath, entryRow.objectId)
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 8
                            spacing: 8

                            CheckBox {
                                Layout.preferredWidth: 28
                                checked: entryRow.checked
                                focusPolicy: Qt.NoFocus
                                onToggled: backend.dirEntryModel.setChecked(entryRow.index, checked)
                            }

                            Label {
                                text: entryRow.isDir ? "▸" : "·"
                                font.bold: true
                                color: entryRow.isDir ? theme.accent : (theme.colors.muted || theme.foreground)
                            }

                            Label {
                                Layout.fillWidth: true
                                LayoutMirroring.enabled: false
                                horizontalAlignment: Text.AlignLeft
                                text: entryRow.name
                                font.pixelSize: theme.textSize
                                font.bold: entryRow.isDir
                                color: theme.foreground
                                elide: Text.ElideRight
                            }

                            Label {
                                Layout.preferredWidth: 82
                                horizontalAlignment: Text.AlignRight
                                text: entryRow.sizeText
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                            }

                            Label {
                                Layout.preferredWidth: 122
                                horizontalAlignment: Text.AlignRight
                                text: entryRow.modTimeText
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                            }

                            Label {
                                visible: page.width > 1020
                                Layout.preferredWidth: 84
                                LayoutMirroring.enabled: false
                                horizontalAlignment: Text.AlignRight
                                text: entryRow.permissions
                                font.family: "monospace"
                                font.pixelSize: 10
                                color: theme.colors.muted || theme.foreground
                            }
                        }
                    }

                    // Empty state with Clear Filter
                    ColumnLayout {
                        anchors.centerIn: parent
                        visible: fileList.count === 0
                        spacing: 8

                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: backend.browseFilter.length > 0
                                  ? qsTr("No files match \"%1\"").arg(backend.browseFilter)
                                  : qsTr("This folder is empty")
                            color: theme.colors.muted || theme.foreground
                        }

                        Button {
                            visible: backend.browseFilter.length > 0
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Clear Filter")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.browseFilter = ""
                        }
                    }
                }

                // Sticky Action / Selection Bar
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: selBarRow.implicitHeight + 14
                    radius: Math.min(6, Math.max(4, theme.radius))
                    color: Qt.alpha(theme.background, 0.72)
                    border.color: Qt.alpha(theme.colors.selection, 0.65)

                    RowLayout {
                        id: selBarRow
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: backend.dirEntryModel.checkedCount > 0
                                  ? qsTr("%1 item(s) selected (%2)").arg(backend.dirEntryModel.checkedCount).arg(backend.dirEntryModel.checkedBytesText)
                                  : qsTr("Select files or restore current folder")
                            font.pixelSize: Math.max(11, theme.textSize - 1)
                            color: theme.foreground
                            elide: Text.ElideRight
                        }

                        Button {
                            objectName: "versionsButton"
                            text: qsTr("Versions (V)")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            onClicked: page.toggleVersionDrawer()
                        }

                        Button {
                            text: qsTr("Preview")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            enabled: fileList.currentIndex >= 0
                            onClicked: {
                                var cur = backend.dirEntryModel.get(fileList.currentIndex)
                                if (cur && !cur.isDir)
                                    backend.previewEntry(cur.fullPath, cur.objectId)
                            }
                        }

                        Button {
                            id: restoreBtn
                            objectName: "openRestoreButton"
                            text: qsTr("Restore…")
                            highlighted: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: {
                                backend.prepareRestoreForSelection()
                                page.openRestoreRequested()
                            }
                            contentItem: Label {
                                text: restoreBtn.text
                                font: restoreBtn.font
                                color: theme.accentForeground
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }
            }
        }

        // -------------------------------------------------------------------
        // Slide-Over Right Drawer: Time Machine File Version History / Preview
        // -------------------------------------------------------------------
        Rectangle {
            objectName: "versionDrawer"
            visible: backend.versionDrawerOpen || backend.previewOpen
            Layout.preferredWidth: 280
            Layout.fillHeight: true
            radius: Math.min(8, Math.max(4, theme.radius))
            color: theme.colors.lighter_background || theme.background
            border.color: Qt.alpha(theme.accent, 0.45)

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: backend.previewOpen ? qsTr("File Preview") : qsTr("Version History")
                        font.bold: true
                        font.pixelSize: theme.textSize + 1
                        color: theme.foreground
                    }
                    Button {
                        text: "✕"
                        flat: true
                        focusPolicy: Qt.NoFocus
                        onClicked: {
                            backend.versionDrawerOpen = false
                            backend.previewOpen = false
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    LayoutMirroring.enabled: false
                    horizontalAlignment: Text.AlignLeft
                    text: backend.previewOpen ? backend.previewTitle : (backend.versionTargetPath || backend.selectedSnapshotSource)
                    font.family: "monospace"
                    font.pixelSize: Math.max(10, theme.textSize - 1)
                    color: theme.colors.muted || theme.foreground
                    elide: Text.ElideMiddle
                }

                // Preview Text Pane
                ScrollView {
                    visible: backend.previewOpen
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true

                    TextArea {
                        readOnly: true
                        LayoutMirroring.enabled: false
                        text: backend.previewContent
                        font.family: "monospace"
                        font.pixelSize: Math.max(11, theme.textSize - 1)
                        wrapMode: Text.Wrap
                        background: Rectangle {
                            color: Qt.alpha(theme.background, 0.7)
                            radius: 4
                        }
                    }
                }

                // Version History List
                ListView {
                    visible: !backend.previewOpen
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 6
                    model: backend.fileVersionModel

                    delegate: Rectangle {
                        id: verItem
                        required property string objectId
                        required property string snapshotTimeText
                        required property string sizeText
                        required property real sizeBytes
                        required property bool changedFromPrevious

                        width: ListView.view.width
                        implicitHeight: verCol.implicitHeight + 14
                        radius: Math.min(6, Math.max(4, theme.radius))
                        color: Qt.alpha(theme.background, 0.5)
                        border.color: changedFromPrevious ? Qt.alpha(theme.accent, 0.5) : Qt.alpha(theme.colors.selection, 0.45)

                        ColumnLayout {
                            id: verCol
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: verItem.snapshotTimeText
                                    font.bold: true
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    color: theme.foreground
                                }
                                Rectangle {
                                    visible: verItem.changedFromPrevious
                                    implicitWidth: chgLbl.implicitWidth + 8
                                    implicitHeight: 16
                                    radius: 3
                                    color: Qt.alpha(theme.accent, 0.22)
                                    Label {
                                        id: chgLbl
                                        anchors.centerIn: parent
                                        text: qsTr("Changed")
                                        font.pixelSize: 9
                                        font.bold: true
                                        color: theme.accent
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: verItem.sizeText
                                    font.pixelSize: Math.max(10, theme.textSize - 1)
                                    color: theme.colors.muted || theme.foreground
                                }
                                Button {
                                    text: qsTr("Restore")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    onClicked: backend.prepareRestoreForVersion(verItem.objectId,
                                                                                backend.versionTargetPath,
                                                                                verItem.sizeBytes)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Guarded Snapshot Delete Confirmation Dialog
    Dialog {
        id: deleteConfirmDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Delete Snapshot?")
        Material.roundedScale: theme.radius
        standardButtons: Dialog.Cancel

        background: Rectangle {
            color: theme.background
            border.color: theme.colors.red || "#f7768e"
            border.width: 1
            radius: Math.min(10, Math.max(4, theme.radius))
        }
        Overlay.modal: Rectangle {
            color: Qt.rgba(0, 0, 0, theme.light ? 0.32 : 0.62)
        }

        ColumnLayout {
            implicitWidth: 420
            spacing: 12
            LayoutMirroring.enabled: translator.isRtl
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: qsTr("This removes the snapshot manifest from the repository. Space is reclaimed during the next full maintenance cycle.")
                wrapMode: Text.Wrap
                color: theme.foreground
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Delete Snapshot")
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        backend.deleteSelectedSnapshot()
                        deleteConfirmDialog.close()
                    }
                }
            }
        }
    }
}
