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
        // Left Pane: Source Filter + Snapshot Timeline
        // -------------------------------------------------------------------
        Rectangle {
            id: leftPane
            readonly property bool drawerOpen: backend.versionDrawerOpen || backend.previewOpen
            Layout.preferredWidth: drawerOpen
                                   ? (page.width < 1050 ? 200 : 236)
                                   : (page.width < 920 ? 216 : 264)
            Layout.minimumWidth: 185
            Layout.fillHeight: true
            clip: true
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
            id: centerPane
            objectName: "fileBrowserPane"
            readonly property bool showModifiedCol: width >= 440
            readonly property bool showModeCol: width >= 570
            readonly property bool compactActionBar: width < 490
            readonly property var currentEntry: (fileList.currentIndex >= 0
                                                 && fileList.currentIndex < backend.dirEntryModel.count)
                                                ? backend.dirEntryModel.get(fileList.currentIndex)
                                                : null

            Layout.fillWidth: true
            Layout.minimumWidth: 260
            Layout.fillHeight: true
            clip: true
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
                    spacing: 6

                    Button {
                        text: "↑"
                        enabled: backend.currentBrowsePath.length > 0
                        flat: true
                        focusPolicy: Qt.NoFocus
                        Layout.preferredWidth: 32
                        onClicked: backend.browseUp()
                    }

                    Flickable {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 40
                        Layout.preferredHeight: Math.max(32, crumbRow.implicitHeight)
                        contentWidth: crumbRow.implicitWidth
                        contentHeight: height
                        flickableDirection: Flickable.HorizontalFlick
                        clip: true

                        RowLayout {
                            id: crumbRow
                            height: parent.height
                            LayoutMirroring.enabled: false
                            spacing: 2

                            Repeater {
                                model: backend.breadcrumbs
                                delegate: RowLayout {
                                    required property int index
                                    required property var modelData
                                    spacing: 2

                                    Label {
                                        visible: index > 0
                                        text: "/"
                                        color: theme.colors.muted || theme.foreground
                                    }

                                    Button {
                                        text: modelData.label
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        leftPadding: 6
                                        rightPadding: 6
                                        font.family: "monospace"
                                        font.pixelSize: Math.max(11, theme.textSize - 1)
                                        onClicked: backend.browseInto(modelData.path)
                                    }
                                }
                            }
                        }
                    }

                    TextField {
                        id: searchField
                        objectName: "snapshotSearchField"
                        Layout.preferredWidth: centerPane.width < 460 ? 124 : 188
                        Layout.minimumWidth: 88
                        Layout.maximumWidth: 220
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
                        Layout.minimumWidth: 60
                        text: qsTr("NAME")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                    Label {
                        Layout.preferredWidth: 74
                        horizontalAlignment: Text.AlignRight
                        text: qsTr("SIZE")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                    Label {
                        visible: centerPane.showModifiedCol
                        Layout.preferredWidth: 116
                        horizontalAlignment: Text.AlignRight
                        text: qsTr("MODIFIED")
                        font.pixelSize: 10
                        font.bold: true
                        color: theme.colors.muted || theme.foreground
                    }
                    Label {
                        visible: centerPane.showModeCol
                        Layout.preferredWidth: 82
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
                        required property real sizeBytes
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
                                    backend.previewEntry(entryRow.fullPath, entryRow.objectId, entryRow.sizeBytes)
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
                                Layout.minimumWidth: 60
                                LayoutMirroring.enabled: false
                                horizontalAlignment: Text.AlignLeft
                                text: entryRow.name
                                font.pixelSize: theme.textSize
                                font.bold: entryRow.isDir
                                color: theme.foreground
                                elide: Text.ElideRight
                            }

                            Label {
                                Layout.preferredWidth: 74
                                horizontalAlignment: Text.AlignRight
                                text: entryRow.sizeText
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                            }

                            Label {
                                visible: centerPane.showModifiedCol
                                Layout.preferredWidth: 116
                                horizontalAlignment: Text.AlignRight
                                text: entryRow.modTimeText
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                            }

                            Label {
                                visible: centerPane.showModeCol
                                Layout.preferredWidth: 82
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

                // Sticky Action / Selection Bar (adapts cleanly without overflow when drawer is open)
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: selBarCol.implicitHeight + 12
                    radius: Math.min(6, Math.max(4, theme.radius))
                    color: Qt.alpha(theme.background, 0.72)
                    border.color: Qt.alpha(theme.colors.selection, 0.65)
                    clip: true

                    ColumnLayout {
                        id: selBarCol
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        spacing: 4

                        Label {
                            visible: centerPane.compactActionBar
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: backend.dirEntryModel.checkedCount > 0
                                  ? qsTr("%1 item(s) selected (%2)").arg(backend.dirEntryModel.checkedCount).arg(backend.dirEntryModel.checkedBytesText)
                                  : qsTr("Select files or restore current folder")
                            font.pixelSize: Math.max(10, theme.textSize - 2)
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideRight
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                visible: !centerPane.compactActionBar
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: backend.dirEntryModel.checkedCount > 0
                                      ? qsTr("%1 item(s) selected (%2)").arg(backend.dirEntryModel.checkedCount).arg(backend.dirEntryModel.checkedBytesText)
                                      : qsTr("Select files or restore current folder")
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.foreground
                                elide: Text.ElideRight
                            }

                            Item {
                                visible: centerPane.compactActionBar
                                Layout.fillWidth: true
                            }

                            Button {
                                objectName: "versionsButton"
                                text: centerPane.width < 340 ? qsTr("Versions") : qsTr("Versions (V)")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                leftPadding: 8
                                rightPadding: 8
                                onClicked: page.toggleVersionDrawer()
                            }

                            Button {
                                objectName: "previewButton"
                                text: qsTr("Preview")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                leftPadding: 8
                                rightPadding: 8
                                enabled: Boolean(centerPane.currentEntry && !centerPane.currentEntry.isDir)
                                onClicked: {
                                    var cur = centerPane.currentEntry
                                    if (cur && !cur.isDir)
                                        backend.previewEntry(cur.fullPath, cur.objectId, cur.sizeBytes)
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
        }

        // -------------------------------------------------------------------
        // Right Split Pane: Time Machine File Version History / File Preview
        // -------------------------------------------------------------------
        Rectangle {
            id: rightDrawer
            objectName: "versionDrawer"
            visible: backend.versionDrawerOpen || backend.previewOpen
            Layout.preferredWidth: backend.previewOpen
                                   ? (page.width >= 1120 ? 372 : (page.width >= 900 ? 324 : 284))
                                   : 280
            Layout.minimumWidth: 260
            Layout.fillHeight: true
            clip: true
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
                        objectName: "closeDrawerButton"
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

                // -----------------------------------------------------------
                // Rich File Preview Pane (Loading / Error / Image / Binary / Text)
                // -----------------------------------------------------------
                ColumnLayout {
                    id: previewPane
                    visible: backend.previewOpen
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 8

                    readonly property bool imageDecodeError: backend.previewIsImage && !backend.previewTooLarge
                                                             && previewImage.status === Image.Error
                    readonly property bool showLoading: backend.previewLoading
                    readonly property bool showError: !showLoading && (backend.previewError.length > 0 || imageDecodeError)
                    readonly property bool showImage: !showLoading && !showError && backend.previewIsImage && !backend.previewTooLarge
                    readonly property bool showBinaryCard: !showLoading && !showError && !showImage
                                                           && (backend.previewTooLarge || backend.previewIsBinary)
                    readonly property bool showText: !showLoading && !showError && !showImage && !showBinaryCard

                    // Metadata chips bar (MIME + size + natural image dimensions)
                    Flow {
                        visible: !previewPane.showLoading && !previewPane.showError
                        Layout.fillWidth: true
                        spacing: 6

                        Rectangle {
                            visible: backend.previewMimeType.length > 0
                            implicitWidth: mimeChipLbl.implicitWidth + 12
                            implicitHeight: 20
                            radius: 4
                            color: Qt.alpha(theme.accent, 0.18)
                            Label {
                                id: mimeChipLbl
                                anchors.centerIn: parent
                                text: backend.previewMimeType
                                font.family: "monospace"
                                font.pixelSize: 10
                                font.bold: true
                                color: theme.accent
                            }
                        }

                        Rectangle {
                            visible: backend.previewSizeBytes >= 0
                            implicitWidth: sizeChipLbl.implicitWidth + 12
                            implicitHeight: 20
                            radius: 4
                            color: Qt.alpha(theme.colors.selection, 0.45)
                            Label {
                                id: sizeChipLbl
                                anchors.centerIn: parent
                                text: backend.previewSizeText
                                font.pixelSize: 10
                                font.bold: true
                                color: theme.foreground
                            }
                        }

                        Rectangle {
                            visible: previewPane.showImage && previewImage.implicitWidth > 0 && previewImage.implicitHeight > 0
                            implicitWidth: dimChipLbl.implicitWidth + 12
                            implicitHeight: 20
                            radius: 4
                            color: Qt.alpha(theme.colors.selection, 0.45)
                            Label {
                                id: dimChipLbl
                                anchors.centerIn: parent
                                text: qsTr("%1 × %2").arg(previewImage.implicitWidth).arg(previewImage.implicitHeight)
                                font.family: "monospace"
                                font.pixelSize: 10
                                font.bold: true
                                color: theme.foreground
                            }
                        }
                    }

                    // 1. Loading State
                    Rectangle {
                        objectName: "previewLoadingState"
                        visible: previewPane.showLoading
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 6
                        color: Qt.alpha(theme.background, 0.6)
                        border.color: Qt.alpha(theme.colors.selection, 0.45)

                        ColumnLayout {
                            anchors.centerIn: parent
                            width: parent.width - 32
                            spacing: 10

                            BusyIndicator {
                                Layout.alignment: Qt.AlignHCenter
                                running: previewPane.showLoading
                            }

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("Loading preview…")
                                font.bold: true
                                font.pixelSize: theme.textSize
                                color: theme.foreground
                            }

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("Fetching object from repository…")
                                font.pixelSize: Math.max(10, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                                wrapMode: Text.Wrap
                            }
                        }
                    }

                    // 2. Error State
                    Rectangle {
                        objectName: "previewErrorState"
                        visible: previewPane.showError
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 6
                        color: Qt.alpha(theme.colors.red || "#f7768e", 0.12)
                        border.color: Qt.alpha(theme.colors.red || "#f7768e", 0.65)

                        ColumnLayout {
                            anchors.centerIn: parent
                            width: parent.width - 28
                            spacing: 10

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("Preview Unavailable")
                                font.bold: true
                                font.pixelSize: theme.textSize + 1
                                color: theme.colors.red || "#f7768e"
                                wrapMode: Text.Wrap
                            }

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: backend.previewError.length > 0
                                      ? backend.previewError
                                      : qsTr("Could not decode image data.")
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.foreground
                                wrapMode: Text.Wrap
                            }

                            Button {
                                id: errorRestoreBtn
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("Restore…")
                                highlighted: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.prepareRestoreForPreview()
                                contentItem: Label {
                                    text: errorRestoreBtn.text
                                    font: errorRestoreBtn.font
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }

                    // 3. Image Preview State
                    ColumnLayout {
                        objectName: "previewImageContainer"
                        visible: previewPane.showImage
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 8

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            color: Qt.alpha(theme.background, 0.78)
                            border.color: Qt.alpha(theme.colors.selection, 0.55)
                            clip: true

                            Image {
                                id: previewImage
                                objectName: "previewImage"
                                anchors.fill: parent
                                anchors.margins: 8
                                source: (backend.previewOpen && backend.previewIsImage && !backend.previewTooLarge)
                                        ? backend.previewDataUri
                                        : ""
                                fillMode: Image.PreserveAspectFit
                                autoTransform: true
                                smooth: true
                                asynchronous: true
                                cache: false
                            }

                            BusyIndicator {
                                anchors.centerIn: parent
                                visible: previewImage.status === Image.Loading
                                running: visible
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: (previewImage.implicitWidth > 0 && previewImage.implicitHeight > 0)
                                      ? qsTr("%1 × %2 px · %3")
                                            .arg(previewImage.implicitWidth)
                                            .arg(previewImage.implicitHeight)
                                            .arg(backend.previewSizeText)
                                      : backend.previewSizeText
                                font.pixelSize: Math.max(10, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                                elide: Text.ElideRight
                            }

                            Button {
                                id: imgRestoreBtn
                                text: qsTr("Restore…")
                                highlighted: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.prepareRestoreForPreview()
                                contentItem: Label {
                                    text: imgRestoreBtn.text
                                    font: imgRestoreBtn.font
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }

                    // 4. Non-Image Binary or Oversized Image Info Card
                    Rectangle {
                        objectName: "previewBinaryCard"
                        visible: previewPane.showBinaryCard
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 6
                        color: Qt.alpha(theme.background, 0.65)
                        border.color: backend.previewTooLarge
                                      ? Qt.alpha(theme.colors.yellow || "#e0af68", 0.65)
                                      : Qt.alpha(theme.colors.selection, 0.55)

                        ColumnLayout {
                            anchors.centerIn: parent
                            width: parent.width - 28
                            spacing: 10

                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                implicitWidth: binBadgeLbl.implicitWidth + 16
                                implicitHeight: 24
                                radius: 4
                                color: backend.previewTooLarge
                                       ? Qt.alpha(theme.colors.yellow || "#e0af68", 0.22)
                                       : Qt.alpha(theme.colors.selection, 0.55)
                                Label {
                                    id: binBadgeLbl
                                    anchors.centerIn: parent
                                    text: backend.previewTooLarge ? qsTr("OVERSIZED IMAGE") : qsTr("BINARY FILE")
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: backend.previewTooLarge
                                           ? (theme.colors.yellow || "#e0af68")
                                           : theme.foreground
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: backend.previewTooLarge
                                      ? qsTr("Image Too Large for Inline Preview")
                                      : qsTr("Inline Preview Unavailable")
                                font.bold: true
                                font.pixelSize: theme.textSize + 1
                                color: theme.foreground
                                wrapMode: Text.Wrap
                            }

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: backend.previewTooLarge
                                      ? qsTr("This image exceeds the 16 MB inline preview limit. Restore the file to view it locally.")
                                      : qsTr("Inline preview is not supported for this binary file type. Restore the file to open it locally.")
                                font.pixelSize: Math.max(11, theme.textSize - 1)
                                color: theme.colors.muted || theme.foreground
                                wrapMode: Text.Wrap
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: metaGrid.implicitHeight + 16
                                radius: 6
                                color: Qt.alpha(theme.colors.lighter_background || theme.background, 0.85)
                                border.color: Qt.alpha(theme.colors.selection, 0.45)

                                GridLayout {
                                    id: metaGrid
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    columns: 2
                                    columnSpacing: 10
                                    rowSpacing: 4

                                    Label {
                                        text: qsTr("Type")
                                        font.pixelSize: 10
                                        font.bold: true
                                        color: theme.colors.muted || theme.foreground
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        LayoutMirroring.enabled: false
                                        horizontalAlignment: Text.AlignLeft
                                        text: backend.previewMimeType || "application/octet-stream"
                                        font.family: "monospace"
                                        font.pixelSize: 10
                                        color: theme.foreground
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        text: qsTr("Size")
                                        font.pixelSize: 10
                                        font.bold: true
                                        color: theme.colors.muted || theme.foreground
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.previewSizeText
                                        font.pixelSize: 10
                                        color: theme.foreground
                                    }

                                    Label {
                                        text: qsTr("Object ID")
                                        font.pixelSize: 10
                                        font.bold: true
                                        color: theme.colors.muted || theme.foreground
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        LayoutMirroring.enabled: false
                                        horizontalAlignment: Text.AlignLeft
                                        text: backend.previewObjectId || "—"
                                        font.family: "monospace"
                                        font.pixelSize: 10
                                        color: theme.foreground
                                        elide: Text.ElideMiddle
                                    }
                                }
                            }

                            Button {
                                id: binRestoreBtn
                                objectName: "previewRestoreButton"
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("Restore…")
                                highlighted: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.prepareRestoreForPreview()
                                contentItem: Label {
                                    text: binRestoreBtn.text
                                    font: binRestoreBtn.font
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }

                    // 5. Text Preview State
                    ColumnLayout {
                        objectName: "previewTextContainer"
                        visible: previewPane.showText
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 6

                        Rectangle {
                            visible: backend.previewTruncated
                            Layout.fillWidth: true
                            implicitHeight: truncLbl.implicitHeight + 12
                            radius: 5
                            color: Qt.alpha(theme.colors.yellow || "#e0af68", 0.18)
                            border.color: Qt.alpha(theme.colors.yellow || "#e0af68", 0.55)

                            Label {
                                id: truncLbl
                                anchors.fill: parent
                                anchors.margins: 6
                                text: qsTr("Showing first 512 KB of %1. Restore the file to view full contents.").arg(backend.previewSizeText)
                                font.pixelSize: 10
                                color: theme.foreground
                                wrapMode: Text.Wrap
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ScrollView {
                                anchors.fill: parent
                                clip: true

                                TextArea {
                                    objectName: "previewTextArea"
                                    readOnly: true
                                    selectByMouse: true
                                    LayoutMirroring.enabled: false
                                    text: backend.previewContent
                                    color: theme.foreground
                                    font.family: "monospace"
                                    font.pixelSize: Math.max(11, theme.textSize - 1)
                                    wrapMode: Text.Wrap
                                    background: Rectangle {
                                        color: Qt.alpha(theme.background, 0.7)
                                        radius: 4
                                        border.color: Qt.alpha(theme.colors.selection, 0.45)
                                    }
                                }
                            }

                            Label {
                                anchors.centerIn: parent
                                visible: backend.previewContent.length === 0
                                text: qsTr("(Empty file)")
                                font.italic: true
                                font.pixelSize: theme.textSize
                                color: theme.colors.muted || theme.foreground
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Item { Layout.fillWidth: true }
                            Button {
                                text: qsTr("Restore…")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.prepareRestoreForPreview()
                            }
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
