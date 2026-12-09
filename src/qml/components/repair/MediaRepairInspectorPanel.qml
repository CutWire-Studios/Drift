pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// What the block picked on the map is, and for a video frame, what it looks like. The frame
// scrubber steps through every frame the file has, in the order the repair tools number them.
PanelFrame {
    id: root

    property bool shown: false

    readonly property MediaRepairController repair: EditorState.mediaRepair
    readonly property mediaRepairReport report: root.repair.report
    readonly property mediaRepairSpan span: root.repair.selectedSpan
    readonly property bool canPreview: root.report.scanned && root.report.frameCount > 0
                                       && !root.report.needsReference

    function hex(offset) {
        return "0x" + Math.floor(offset).toString(16).toUpperCase()
    }

    AssetsPanelHeader {
        id: header
        width: parent.width
        height: Theme.panelHeaderHeight
        title: qsTr("Inspector")
    }

    Flickable {
        id: scroller
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingMd
        visible: root.report.scanned
        clip: true
        contentWidth: width
        contentHeight: content.height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        Column {
            id: content
            width: scroller.width
            spacing: Theme.spacingMd

            // The frame preview, letterboxed into a 16:9 box whatever the frame's shape.
            Rectangle {
                width: parent.width
                height: Math.round(width * 9 / 16)
                visible: root.canPreview
                color: Theme.c.mediaRepair.frameBackground
                radius: Theme.c.mediaRepair.cardRadius

                Image {
                    id: frameImage
                    anchors.fill: parent
                    anchors.margins: 1
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                    source: root.repair.previewUrl
                    visible: root.repair.previewUrl.length > 0 && root.repair.previewError.length === 0
                }
                CircularProgress {
                    anchors.centerIn: parent
                    visible: root.repair.previewBusy
                    indeterminate: true
                    size: Theme.iconSizeMd
                }
                ThemedLabel {
                    anchors.centerIn: parent
                    width: parent.width - 2 * Theme.spacingLg
                    horizontalAlignment: Text.AlignHCenter
                    visible: !root.repair.previewBusy && !frameImage.visible
                    text: root.repair.previewError.length > 0 ? root.repair.previewError
                          : qsTr("Pick a frame on the map or with the slider below to see it.")
                }
            }

            Item {
                width: parent.width
                height: Theme.controlHeight
                visible: root.canPreview

                IconButton {
                    id: prevButton
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: Theme.icons.stepBack
                    tooltip: qsTr("Previous frame")
                    enabled: root.repair.previewFrame > 0
                    onClicked: root.repair.selectFrame(root.repair.previewFrame - 1)
                }
                ThemedSlider {
                    id: frameSlider
                    anchors.left: prevButton.right
                    anchors.right: nextButton.left
                    anchors.leftMargin: Theme.spacingSm
                    anchors.rightMargin: Theme.spacingSm
                    anchors.verticalCenter: parent.verticalCenter
                    from: 0
                    to: Math.max(1, root.report.frameCount - 1)
                    stepSize: 1
                    value: Math.max(0, root.repair.previewFrame)
                    valueFormatter: v => qsTr("Frame %1").arg(Math.round(v) + 1)
                    onMoved: root.repair.selectFrame(Math.round(value))
                }
                IconButton {
                    id: nextButton
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: Theme.icons.stepForward
                    tooltip: qsTr("Next frame")
                    enabled: root.repair.previewFrame < root.report.frameCount - 1
                    onClicked: root.repair.selectFrame(root.repair.previewFrame + 1)
                }
            }

            ThemedLabel {
                width: parent.width
                visible: root.canPreview
                text: root.repair.previewFrame >= 0
                      ? qsTr("Frame %1 of %2").arg(root.repair.previewFrame + 1).arg(root.report.frameCount)
                      : qsTr("%n frame(s) in this file", "", root.report.frameCount)
            }

            Rectangle {
                width: parent.width
                height: detail.implicitHeight + 2 * Theme.spacingMd
                visible: root.span.valid
                radius: Theme.c.mediaRepair.cardRadius
                color: Theme.c.mediaRepair.cardBackground
                border.width: Theme.c.mediaRepair.cardBorderWidth
                border.color: Theme.c.mediaRepair.cardBorder

                Grid {
                    id: detail
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: Theme.spacingMd
                    columns: 2
                    columnSpacing: Theme.spacingLg
                    rowSpacing: Theme.spacingXs

                    ThemedLabel { text: qsTr("Contents") }
                    ThemedLabel {
                        tone: "default"
                        text: root.repair.label(root.span.kind)
                              + (root.span.box.length > 0 ? " ‘" + root.span.box + "’" : "")
                    }
                    ThemedLabel { text: qsTr("Decoding"); visible: root.span.frame >= 0 }
                    ThemedLabel {
                        visible: root.span.frame >= 0
                        tone: "default"
                        color: root.span.health === "error" ? Theme.c.mediaRepair.healthError
                               : root.span.health === "concealed" ? Theme.c.mediaRepair.healthConcealed
                               : Theme.c.themedLabel.foreground
                        text: root.repair.label(root.span.health)
                    }
                    ThemedLabel { text: qsTr("Frame"); visible: root.span.frame >= 0 }
                    ThemedLabel {
                        visible: root.span.frame >= 0
                        tone: "default"
                        text: root.span.gop >= 0 ? qsTr("%1 (group %2)").arg(root.span.frame + 1).arg(root.span.gop + 1)
                                                 : String(root.span.frame + 1)
                    }
                    ThemedLabel { text: qsTr("Time"); visible: root.span.ptsSeconds >= 0 }
                    ThemedLabel {
                        visible: root.span.ptsSeconds >= 0
                        tone: "default"
                        text: qsTr("%1 s").arg(root.span.ptsSeconds.toFixed(3))
                    }
                    ThemedLabel { text: qsTr("Position") }
                    ThemedLabel {
                        tone: "default"
                        font.family: Theme.monoFontFamily
                        text: root.hex(root.span.offset)
                    }
                    ThemedLabel { text: qsTr("Size") }
                    ThemedLabel {
                        tone: "default"
                        text: DownloadFormat.formatBytes(root.span.size)
                    }
                }
            }

            ThemedLabel {
                width: parent.width
                visible: root.span.valid && root.span.partial
                color: Theme.c.mediaRepair.flagPartial
                text: qsTr("This frame is cut short: the file ends, or the next block starts, before its data does.")
            }
            ThemedLabel {
                width: parent.width
                visible: root.span.valid && root.span.pastEof
                color: Theme.c.mediaRepair.flagPastEof
                text: qsTr("The file's index points past its end. The recording was cut off before this was written.")
            }
            ThemedLabel {
                width: parent.width
                visible: !root.span.valid
                text: qsTr("Click a block on the map to see what it holds.")
            }
        }
    }

    EmptyState {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingLg
        visible: !root.report.scanned
        compact: true
        glyph: Theme.icons.eye
        title: qsTr("Nothing to inspect yet")
        hint: qsTr("Check a file, then click a block on its map to see what it holds.")
    }
}
