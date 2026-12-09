pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// The files the Media Repair workspace is looking at: bin videos and files from disk that were
// never imported (a file the import refused is exactly the one this is for). Each row shows the
// quick check until a full check has run, then its verdict.
PanelFrame {
    id: root

    property bool shown: false
    // The phone page: only bin videos, whose files were copied in at import. A picked document
    // has no path the scanner can open there.
    property bool binOnly: false

    readonly property MediaRepairController repair: EditorState.mediaRepair
    readonly property mediaRepairReport report: root.repair.report

    function verdictColor(verdict, health) {
        const c = Theme.c.mediaRepair
        if (verdict === "healthy")
            return c.verdictHealthy
        if (verdict === "damaged")
            return c.verdictDamaged
        if (verdict === "unrecoverable")
            return c.verdictUnrecoverable
        if (health === "damaged")
            return c.verdictDamaged
        if (health === "ok")
            return c.verdictHealthy
        return c.verdictPending
    }

    function addFromDisk() {
        const urls = FileDialogs.openFiles(qsTr("Check Video Files"),
                                           [AssetLibrary.mediaNameFilter(), qsTr("All Files (*)")])
        if (urls.length === 0)
            return
        const ids = root.repair.addFiles(urls)
        if (ids.length > 0) {
            root.repair.setCurrentFile(ids[0])
            root.repair.scanAll()
        }
    }

    function chooseReferenceFromDisk() {
        const url = FileDialogs.openFile(qsTr("Reference Clip"), [AssetLibrary.mediaNameFilter()])
        if (url && url.toString() !== "")
            root.repair.setReferencePath(root.repair.currentFileId, url.toString())
    }

    AssetsPanelHeader {
        id: header
        width: parent.width
        height: Theme.panelHeaderHeight
        title: qsTr("Files")

        Row {
            anchors.right: parent.right
            anchors.rightMargin: Theme.spacingMd
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.spacingXs

            IconButton {
                glyph: Theme.icons.film
                tooltip: qsTr("Add a video from the media bin")
                onClicked: binPicker.open()
            }
            IconButton {
                visible: !root.binOnly
                glyph: Theme.icons.folderInput
                tooltip: qsTr("Add video files from disk")
                onClicked: root.addFromDisk()
            }
            IconButton {
                glyph: Theme.icons.search
                tooltip: qsTr("Check every file not checked yet")
                enabled: root.repair.files.count > 0
                onClicked: root.repair.scanAll()
            }
        }
    }

    ListView {
        id: list
        anchors.top: header.bottom
        anchors.topMargin: Theme.spacingSm
        anchors.bottom: referenceBox.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Theme.spacingMd
        anchors.rightMargin: Theme.spacingMd
        clip: true
        spacing: 2
        model: root.repair.files
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        delegate: Rectangle {
            id: row

            required property string fileId
            required property string name
            required property string health
            required property string healthReason
            required property string scanState
            required property real progress
            required property string phase
            required property string error
            required property string verdict
            required property int frameCount
            required property int badFrames
            required property int recoveredFrames
            required property bool current

            readonly property string detail: {
                if (row.scanState === "scanning")
                    return row.phase.length > 0 ? row.phase : root.repair.label("scanning")
                if (row.scanState === "failed")
                    return row.error
                if (row.scanState === "done") {
                    if (row.recoveredFrames > 0)
                        return qsTr("%1 · %n frame(s) recovered", "", row.recoveredFrames).arg(root.repair.label(row.verdict))
                    if (row.badFrames > 0)
                        return qsTr("%1 · %n damaged frame(s)", "", row.badFrames).arg(root.repair.label(row.verdict))
                    return root.repair.label(row.verdict)
                }
                if (row.scanState === "cancelled")
                    return root.repair.label("cancelled")
                if (row.health === "damaged")
                    return row.healthReason
                if (row.health === "ok")
                    return qsTr("Structure looks fine. Check to decode every frame.")
                return root.repair.label("idle")
            }

            width: ListView.view.width
            height: Math.max(Theme.controlHeight * 1.6, Theme.touchInput ? Theme.androidMinTouchTarget : 0)
            radius: Theme.c.mediaRepair.rowRadius
            color: row.current ? Theme.c.mediaRepair.rowSelected
                   : rowHover.hovered ? Theme.c.mediaRepair.rowHover : Theme.c.panelFrame.background
            border.width: row.current ? 1 : 0
            border.color: Theme.c.mediaRepair.rowSelectedBorder

            HoverHandler { id: rowHover }
            TapHandler {
                onTapped: root.repair.setCurrentFile(row.fileId)
            }

            Rectangle {
                id: dot
                anchors.left: parent.left
                anchors.leftMargin: Theme.spacingMd
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.spacingMd
                height: Theme.spacingMd
                radius: width / 2
                color: root.verdictColor(row.verdict, row.health)
            }

            Column {
                anchors.left: dot.right
                anchors.leftMargin: Theme.spacingMd
                anchors.right: actions.left
                anchors.rightMargin: Theme.spacingSm
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                ThemedLabel {
                    width: parent.width
                    tone: "default"
                    size: "sm"
                    wrapMode: Text.NoWrap
                    elide: Text.ElideMiddle
                    text: row.name
                }
                ThemedLabel {
                    width: parent.width
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    color: row.scanState === "failed" ? Theme.c.mediaRepair.error : Theme.c.themedLabel.foregroundMuted
                    text: row.detail
                }
                ThemedProgressBar {
                    width: parent.width
                    visible: row.scanState === "scanning"
                    barHeight: 2
                    value: row.progress
                }
            }

            Row {
                id: actions
                anchors.right: parent.right
                anchors.rightMargin: Theme.spacingXs
                anchors.verticalCenter: parent.verticalCenter

                IconButton {
                    visible: row.scanState !== "scanning" && row.scanState !== "done"
                    glyph: Theme.icons.search
                    tooltip: qsTr("Check this file")
                    onClicked: {
                        root.repair.setCurrentFile(row.fileId)
                        root.repair.scan(row.fileId)
                    }
                }
                IconButton {
                    visible: row.scanState === "scanning"
                    glyph: Theme.icons.x
                    tooltip: qsTr("Stop checking")
                    onClicked: root.repair.cancelScan(row.fileId)
                }
                IconButton {
                    visible: row.scanState !== "scanning" && (row.current || rowHover.hovered || Theme.touchInput)
                    glyph: Theme.icons.trash
                    tooltip: qsTr("Remove from the list. The file itself is kept.")
                    onClicked: root.repair.removeFile(row.fileId)
                }
            }
        }
    }

    // A healthy clip from the same camera supplies the decoder settings a file without its index
    // lost; the engine asks for one through needsReference.
    Rectangle {
        id: referenceBox
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingMd
        visible: root.report.valid
        height: visible ? referenceColumn.implicitHeight + 2 * Theme.spacingMd : 0
        radius: Theme.c.mediaRepair.cardRadius
        color: Theme.c.mediaRepair.cardBackground
        border.width: Theme.c.mediaRepair.cardBorderWidth
        border.color: root.report.needsReference ? Theme.c.mediaRepair.verdictDamaged : Theme.c.mediaRepair.cardBorder

        Column {
            id: referenceColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.spacingMd
            spacing: Theme.spacingSm

            ThemedLabel {
                width: parent.width
                tone: "default"
                font.weight: Font.Medium
                text: qsTr("Reference clip")
            }
            ThemedLabel {
                width: parent.width
                text: root.report.needsReference
                      ? qsTr("This file lost the settings needed to decode it. Pick a working clip recorded with the same camera and settings, then check again.")
                      : root.report.referencePath.length > 0
                        ? root.report.referencePath
                        : qsTr("Optional. A working clip from the same camera helps decode files that lost their index.")
                elide: Text.ElideMiddle
            }
            Flow {
                width: parent.width
                spacing: Theme.spacingSm

                ThemedButton {
                    variant: root.report.needsReference ? "primary" : "secondary"
                    glyph: Theme.icons.film
                    text: qsTr("From bin…")
                    onClicked: referencePicker.open()
                }
                ThemedButton {
                    visible: !root.binOnly
                    variant: "secondary"
                    glyph: Theme.icons.folderInput
                    text: qsTr("From disk…")
                    onClicked: root.chooseReferenceFromDisk()
                }
                ThemedButton {
                    visible: root.report.referencePath.length > 0
                    variant: "ghost"
                    text: qsTr("Clear")
                    onClicked: root.repair.setReferencePath(root.repair.currentFileId, "")
                }
                ThemedButton {
                    visible: root.report.referencePath.length > 0 && root.report.state !== "scanning"
                    variant: "secondary"
                    glyph: Theme.icons.refresh
                    text: qsTr("Check again")
                    onClicked: root.repair.scan(root.repair.currentFileId)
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
        visible: root.repair.files.count === 0
        compact: true
        glyph: Theme.icons.film
        title: qsTr("No files to check")
        hint: root.binOnly ? qsTr("Pick a video from the media bin to look for damage and save what still plays.")
                           : qsTr("Add a video from the media bin or from disk to look for damage and save what still plays.")
        actionText: qsTr("Add from bin")
        actionVariant: "primary"
        onActionTriggered: binPicker.open()
        secondaryText: root.binOnly ? "" : qsTr("Add from disk")
        onSecondaryTriggered: root.addFromDisk()
    }

    BinAssetPicker {
        id: binPicker
        kinds: ["video"]
        importTitle: qsTr("Check Video File")
        onPicked: assetId => root.repair.openAsset(assetId)
    }

    BinAssetPicker {
        id: referencePicker
        kinds: ["video"]
        importTitle: qsTr("Reference Clip")
        onPicked: assetId => root.repair.setReferenceAsset(root.repair.currentFileId, assetId)
    }
}
