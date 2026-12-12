import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: root

    property string severity: "info" // "success", "info", "warning", "error", "neutral"
    property string title: ""
    property string message: ""
    property string codePath: ""
    property string primaryText: ""
    property string secondaryText: ""

    signal primaryClicked()
    signal secondaryClicked()

    readonly property color stripeColor: {
        if (severity === "success") return theme.colors.green || "#9ece6a"
        if (severity === "warning") return theme.colors.yellow || "#e0af68"
        if (severity === "error") return theme.colors.red || "#f7768e"
        if (severity === "info") return theme.colors.blue || "#7aa2f7"
        return theme.colors.muted || "#71717a"
    }

    implicitHeight: contentRow.implicitHeight + 24
    radius: Math.min(8, Math.max(4, theme.radius))
    color: Qt.alpha(stripeColor, theme.light ? 0.10 : 0.14)
    border.color: Qt.alpha(stripeColor, 0.45)
    border.width: 1
    clip: true

    Rectangle {
        width: 4
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        color: root.stripeColor
    }

    RowLayout {
        id: contentRow
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 14
        anchors.topMargin: 12
        anchors.bottomMargin: 12
        spacing: 12

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            Label {
                visible: root.title.length > 0
                Layout.fillWidth: true
                text: root.title
                font.pixelSize: theme.textSize + 1
                font.bold: true
                color: theme.foreground
                wrapMode: Text.Wrap
            }

            Label {
                visible: root.message.length > 0
                Layout.fillWidth: true
                text: root.message
                font.pixelSize: theme.textSize
                color: theme.colors.dark_foreground || theme.foreground
                wrapMode: Text.Wrap
            }

            Rectangle {
                visible: root.codePath.length > 0
                Layout.fillWidth: true
                Layout.topMargin: 2
                implicitHeight: pathLabel.implicitHeight + 8
                radius: Math.min(4, theme.radius)
                color: Qt.alpha(theme.background, 0.65)
                border.color: Qt.alpha(theme.colors.selection, 0.5)

                Label {
                    id: pathLabel
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    anchors.topMargin: 4
                    anchors.bottomMargin: 4
                    LayoutMirroring.enabled: false
                    horizontalAlignment: Text.AlignLeft
                    text: root.codePath
                    font.family: "monospace"
                    font.pixelSize: Math.max(11, theme.textSize - 1)
                    color: root.stripeColor
                    elide: Text.ElideMiddle
                }
            }
        }

        RowLayout {
            spacing: 8
            visible: root.primaryText.length > 0 || root.secondaryText.length > 0

            Button {
                visible: root.secondaryText.length > 0
                text: root.secondaryText
                flat: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: root.secondaryClicked()
            }

            Button {
                id: primaryBtn
                visible: root.primaryText.length > 0
                text: root.primaryText
                highlighted: root.severity !== "neutral"
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: root.primaryClicked()
                contentItem: Label {
                    text: primaryBtn.text
                    font: primaryBtn.font
                    color: primaryBtn.highlighted ? theme.accentForeground : theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
