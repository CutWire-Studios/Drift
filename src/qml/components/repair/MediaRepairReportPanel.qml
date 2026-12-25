pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// The verdict on the current file and what led to it: what the file is, how many frames decode,
// what was recovered, and the scanner's findings in plain words.
PanelFrame {
    id: root

    property bool shown: false

    readonly property MediaRepairController repair: EditorState.mediaRepair
    readonly property mediaRepairReport report: root.repair.report

    readonly property color verdictColor: {
        const c = Theme.c.mediaRepair
        switch (root.report.verdict) {
        case "healthy": return c.verdictHealthy
        case "damaged": return c.verdictDamaged
        case "unrecoverable": return c.verdictUnrecoverable
        }
        return c.verdictPending
    }

    readonly property string summary: {
        const r = root.report
        if (r.state === "scanning")
            return qsTr("Still checking. The numbers below fill in as it goes.")
        switch (r.verdict) {
        case "healthy":
            return qsTr("Every frame decodes. Nothing needs repairing.")
        case "damaged":
            if (r.carved)
                return qsTr("The file's index is missing, so it won't open in most players. Drift found the frames in the raw data and can save them.")
            if (r.canTrim)
                return qsTr("Parts of this file are damaged. The clean part can be saved as its own file.")
            return qsTr("Parts of this file are damaged. Frames that still decode can be saved as images.")
        case "unrecoverable":
            return qsTr("No usable video was found in this file.")
        }
        return qsTr("Check the file to see whether it is damaged and what can be saved.")
    }

    function seconds(value) {
        return qsTr("%1 s").arg(Number(value).toFixed(2))
    }

    component Fact: Row {
        id: fact
        property string label: ""
        property string value: ""
        property color valueColor: Theme.c.themedLabel.foreground
        width: parent ? parent.width : 0
        spacing: Theme.spacingMd
        visible: fact.value.length > 0

        ThemedLabel {
            width: Math.round(fact.width * 0.45)
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
            text: fact.label
        }
        ThemedLabel {
            width: fact.width - Math.round(fact.width * 0.45) - fact.spacing
            tone: "default"
            color: fact.valueColor
            wrapMode: Text.NoWrap
            elide: Text.ElideMiddle
            text: fact.value
        }
    }

    component Card: Rectangle {
        default property alias body: cardColumn.data
        property string title: ""
        width: parent ? parent.width : 0
        height: cardColumn.implicitHeight + 2 * Theme.spacingMd
        radius: Theme.c.mediaRepair.cardRadius
        color: Theme.c.mediaRepair.cardBackground
        border.width: Theme.c.mediaRepair.cardBorderWidth
        border.color: Theme.c.mediaRepair.cardBorder

        Column {
            id: cardColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.spacingMd
            spacing: Theme.spacingXs
        }
    }

    AssetsPanelHeader {
        id: header
        width: parent.width
        height: Theme.panelHeaderHeight
        title: qsTr("Report")
    }

    Flickable {
        id: scroller
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingMd
        visible: root.report.valid
        clip: true
        contentWidth: width
        contentHeight: content.height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        Column {
            id: content
            width: scroller.width
            spacing: Theme.spacingMd

            Row {
                width: parent.width
                spacing: Theme.spacingMd

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.spacingLg
                    height: Theme.spacingLg
                    radius: width / 2
                    color: root.verdictColor
                }
                ThemedLabel {
                    anchors.verticalCenter: parent.verticalCenter
                    size: "base"
                    tone: "default"
                    font.weight: Font.Medium
                    text: root.report.state === "scanning" ? root.repair.label("scanning")
                                                           : root.repair.label(root.report.verdict)
                }
            }

            ThemedLabel {
                width: parent.width
                size: "sm"
                text: root.summary
            }

            ThemedLabel {
                width: parent.width
                visible: !root.report.scanned && root.report.healthReason.length > 0
                color: Theme.c.mediaRepair.verdictDamaged
                text: qsTr("Quick check: %1").arg(root.report.healthReason)
            }

            ThemedButton {
                visible: root.report.state !== "scanning" && root.report.state !== "done"
                variant: "primary"
                glyph: Theme.icons.search
                text: qsTr("Check file")
                onClicked: root.repair.scan(root.repair.currentFileId)
            }

            Card {
                visible: root.report.scanned

                Fact {
                    label: qsTr("Format")
                    value: root.report.container.toUpperCase()
                }
                Fact {
                    label: qsTr("Video")
                    value: root.report.width > 0
                           ? qsTr("%1 · %2×%3").arg(root.report.codec).arg(root.report.width).arg(root.report.height)
                           : root.report.codec
                }
                Fact {
                    label: qsTr("Frame rate")
                    value: root.report.fps > 0 ? qsTr("%1 fps").arg(Number(root.report.fps).toFixed(2)) : ""
                }
                Fact {
                    label: qsTr("Length")
                    value: root.report.durationSeconds > 0 ? root.seconds(root.report.durationSeconds) : ""
                }
                Fact {
                    label: qsTr("File size")
                    value: DownloadFormat.formatBytes(root.report.fileSize)
                }
                Fact {
                    label: qsTr("Index")
                    value: root.report.hasIndex ? qsTr("Present") : qsTr("Missing")
                    valueColor: root.report.hasIndex ? Theme.c.themedLabel.foreground : Theme.c.mediaRepair.verdictDamaged
                }
                Fact {
                    label: qsTr("Opens in players")
                    value: root.report.opens ? qsTr("Yes") : qsTr("No")
                }
                Fact {
                    label: qsTr("Cut off at")
                    value: root.report.truncatedAt < 0 ? ""
                           : root.report.truncatedAt < root.report.fileSize
                             ? qsTr("%1 of %2").arg(DownloadFormat.formatBytes(root.report.truncatedAt))
                               .arg(DownloadFormat.formatBytes(root.report.fileSize))
                             : qsTr("At the end of the file")
                    valueColor: Theme.c.mediaRepair.verdictDamaged
                }
            }

            Card {
                visible: root.report.scanned && root.report.videoFrames > 0

                Fact {
                    label: qsTr("Frames")
                    value: qsTr("%1 (%n keyframe(s))", "", root.report.keyframes).arg(root.report.videoFrames)
                }
                Fact {
                    label: root.repair.label("ok")
                    value: String(root.report.decodedOk)
                    valueColor: Theme.c.mediaRepair.verdictHealthy
                }
                Fact {
                    label: root.repair.label("concealed")
                    value: root.report.concealed > 0 ? String(root.report.concealed) : ""
                    valueColor: Theme.c.mediaRepair.healthConcealed
                }
                Fact {
                    label: root.repair.label("error")
                    value: root.report.errors > 0 ? String(root.report.errors) : ""
                    valueColor: Theme.c.mediaRepair.healthError
                }
                Fact {
                    label: qsTr("Missing frames")
                    value: root.report.missingSamples > 0 ? String(root.report.missingSamples) : ""
                    valueColor: Theme.c.mediaRepair.healthError
                }
                Fact {
                    label: qsTr("Timing gaps")
                    value: root.report.timestampGaps > 0 ? String(root.report.timestampGaps) : ""
                }
            }

            Card {
                visible: root.report.carved

                Fact {
                    label: qsTr("Recovered frames")
                    value: String(root.report.carvedComplete + root.report.carvedPartial)
                    valueColor: Theme.c.mediaRepair.verdictHealthy
                }
                Fact {
                    label: qsTr("Cut short")
                    value: root.report.carvedPartial > 0 ? String(root.report.carvedPartial) : ""
                }
                Fact {
                    label: qsTr("Keyframes")
                    value: String(root.report.carvedKeys)
                }
            }

            Card {
                visible: root.report.cleanOutSeconds > root.report.cleanInSeconds

                Fact {
                    label: qsTr("Longest clean part")
                    value: qsTr("%1 – %2").arg(root.seconds(root.report.cleanInSeconds))
                                         .arg(root.seconds(root.report.cleanOutSeconds))
                }
            }

            ThemedLabel {
                width: parent.width
                visible: root.report.needsReference
                color: Theme.c.mediaRepair.verdictDamaged
                text: qsTr("The decoder settings are missing from this file. Add a reference clip in the Files panel and check again.")
            }

            ThemedLabel {
                width: parent.width
                visible: root.report.findings.length > 0
                tone: "default"
                font.weight: Font.Medium
                text: qsTr("Findings")
            }
            Repeater {
                model: root.report.findings

                ThemedLabel {
                    required property string modelData
                    width: content.width
                    text: "• " + modelData
                }
            }
        }
    }

    EmptyState {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingLg
        visible: !root.report.valid
        compact: true
        glyph: Theme.icons.fileText
        title: qsTr("No file selected")
        hint: qsTr("Pick a file in the Files panel to see its report.")
    }
}
