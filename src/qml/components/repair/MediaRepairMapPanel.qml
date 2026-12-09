pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// The current file's layout as a block map: what each stretch of bytes holds and how well it
// decodes. Hover a cell for a one-line summary, click it to inspect it (the Inspector panel).
PanelFrame {
    id: root

    property bool shown: false
    property real cellSize: Theme.touchInput ? 10 : 8

    // A block was clicked or tapped (and selected).
    signal blockActivated()

    readonly property MediaRepairController repair: EditorState.mediaRepair
    readonly property mediaRepairReport report: root.repair.report
    readonly property bool hasMap: root.report.fileSize > 0
                                   && (root.repair.showRecovered ? root.report.hasRecoveredLayout : root.report.hasIndexLayout)
    readonly property mediaRepairSpan hoverSpan: root.repair.spanAt(map.hoveredOffset, root.repair.showRecovered)

    function hex(offset) {
        return "0x" + Math.floor(offset).toString(16).toUpperCase()
    }

    function kindColor(kind) {
        const c = Theme.c.mediaRepair
        switch (kind) {
        case 0: return c.kindBox
        case 1: return c.kindKeyframe
        case 2: return c.kindPFrame
        case 3: return c.kindBFrame
        case 4: return c.kindAudio
        case 5: return c.kindOtherMedia
        case 6: return c.kindRecoveredKeyframe
        case 7: return c.kindRecoveredFrame
        case 8: return c.kindGap
        case 9: return c.kindTruncated
        }
        return c.kindUnmapped
    }

    function spanSummary(span) {
        if (!span.valid)
            return ""
        let text = root.repair.label(span.kind)
        if (span.box.length > 0)
            text += " ‘" + span.box + "’"
        if (span.frame >= 0)
            text += " · " + qsTr("frame %1").arg(span.frame + 1)
        text += " · " + DownloadFormat.formatBytes(span.size) + " " + qsTr("at %1").arg(root.hex(span.offset))
        if (span.health === "concealed" || span.health === "error")
            text += " · " + root.repair.label(span.health)
        if (span.partial)
            text += " · " + qsTr("cut short")
        if (span.pastEof)
            text += " · " + qsTr("past the end of the file")
        return text
    }

    AssetsPanelHeader {
        id: header
        width: parent.width
        height: Theme.panelHeaderHeight
        title: qsTr("Block map")

        Row {
            anchors.right: parent.right
            anchors.rightMargin: Theme.spacingMd
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.spacingXs
            visible: root.report.hasRecoveredLayout

            ThemedChip {
                text: qsTr("Index")
                tooltip: qsTr("Where the file's own index says each frame is")
                selected: !root.repair.showRecovered
                onClicked: root.repair.showRecovered = false
            }
            ThemedChip {
                text: qsTr("Recovered")
                tooltip: qsTr("The frames found by reading the raw data")
                selected: root.repair.showRecovered
                onClicked: root.repair.showRecovered = true
            }
        }
    }

    // Scan progress, above the map so the layout can fill in underneath while it runs.
    Item {
        id: progressRow
        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingMd
        height: visible ? Theme.controlHeightSm : 0
        visible: root.report.state === "scanning"

        ThemedLabel {
            id: phaseLabel
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width * 0.5)
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
            text: root.report.phase.length > 0 ? root.report.phase : root.repair.label("scanning")
        }
        ThemedProgressBar {
            anchors.left: phaseLabel.right
            anchors.leftMargin: Theme.spacingMd
            anchors.right: stopButton.left
            anchors.rightMargin: Theme.spacingMd
            anchors.verticalCenter: parent.verticalCenter
            barHeight: Theme.spacingXs
            value: root.report.progress
        }
        IconButton {
            id: stopButton
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            glyph: Theme.icons.x
            tooltip: qsTr("Stop checking")
            onClicked: root.repair.cancelScan(root.repair.currentFileId)
        }
    }

    Rectangle {
        id: mapFrame
        anchors.top: progressRow.bottom
        anchors.topMargin: Theme.spacingMd
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: statusLine.top
        anchors.leftMargin: Theme.spacingMd
        anchors.rightMargin: Theme.spacingMd
        anchors.bottomMargin: Theme.spacingSm
        color: Theme.c.mediaRepair.mapBackground
        visible: root.hasMap

        BlockMapItem {
            id: map
            anchors.fill: parent
            controller: root.repair
            recovered: root.repair.showRecovered
            colors: Theme.c.mediaRepair
            cellSize: root.cellSize
            cellGap: 1
            selectionOffset: root.repair.selectedSpan.valid ? root.repair.selectedSpan.offset : -1
            selectionSize: root.repair.selectedSpan.size
            onCellActivated: offset => {
                root.repair.selectAt(offset)
                root.blockActivated()
            }
        }
    }

    ThemedLabel {
        id: statusLine
        anchors.bottom: legend.top
        anchors.bottomMargin: Theme.spacingSm
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Theme.spacingMd
        anchors.rightMargin: Theme.spacingMd
        visible: root.hasMap
        wrapMode: Text.NoWrap
        elide: Text.ElideRight
        tone: root.hoverSpan.valid ? "default" : "muted"
        text: root.hoverSpan.valid ? root.spanSummary(root.hoverSpan)
              : qsTr("Each block is %1 of the file, read left to right. Click one to inspect it.")
                .arg(DownloadFormat.formatBytes(Math.round(map.bytesPerCell)))
    }

    Flow {
        id: legend
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingLg
        visible: root.hasMap
        height: visible ? implicitHeight : 0

        Repeater {
            model: map.presentKinds

            Row {
                id: entry
                required property int modelData
                spacing: Theme.spacingXs

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.spacingMd
                    height: Theme.spacingMd
                    color: root.kindColor(entry.modelData)
                }
                ThemedLabel {
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.NoWrap
                    text: root.repair.label(root.repair.kindNames[entry.modelData])
                }
            }
        }

        // The overlays, shown whenever there is a map: a glitch can sit under any kind.
        Row {
            spacing: Theme.spacingXs
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.spacingMd
                height: Theme.spacingMd
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: parent.height * 0.4
                    color: Theme.c.mediaRepair.healthConcealed
                }
            }
            ThemedLabel {
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.NoWrap
                text: root.repair.label("concealed")
            }
        }
        Row {
            spacing: Theme.spacingXs
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.spacingMd
                height: Theme.spacingMd
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: parent.height * 0.4
                    color: Theme.c.mediaRepair.healthError
                }
            }
            ThemedLabel {
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.NoWrap
                text: root.repair.label("error")
            }
        }
    }

    EmptyState {
        anchors.top: progressRow.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingLg
        visible: !root.hasMap
        compact: true
        glyph: root.report.state === "scanning" ? Theme.icons.spinner : Theme.icons.grid
        glyphSpinning: root.report.state === "scanning"
        title: !root.report.valid ? qsTr("No file selected")
               : root.report.state === "scanning" ? qsTr("Reading the file…")
               : root.report.state === "failed" ? qsTr("The file could not be checked")
               : qsTr("Not checked yet")
        hint: !root.report.valid ? qsTr("Add a video in the Files panel to see how it is laid out.")
              : root.report.state === "failed" ? root.report.error
              : root.report.state === "scanning" ? ""
              : qsTr("Checking reads the whole file and decodes every frame.")
        actionText: root.report.valid && root.report.state !== "scanning" ? qsTr("Check file") : ""
        actionVariant: "primary"
        onActionTriggered: root.repair.scan(root.repair.currentFileId)
    }
}
