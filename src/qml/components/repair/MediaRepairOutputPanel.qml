pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// What can be saved from the current file: stills of its frames, a clip rebuilt from the frames
// found in the raw data, or a copy of its longest clean stretch. One export runs at a time; the
// source file is never changed.
PanelFrame {
    id: root

    property bool shown: false
    // The phone page: outputs go where suggestedOutputPath puts them, and into the bin.
    property bool compact: false

    // A folder or file the user picked instead of the suggestion; cleared with the file.
    property string framesPath: ""
    property string rebuildPath: ""
    property string trimPath: ""
    property string stillFormat: "png"

    readonly property MediaRepairController repair: EditorState.mediaRepair
    readonly property mediaRepairReport report: root.repair.report
    readonly property bool idle: root.report.valid && !root.repair.operationBusy

    function suggested(kind) {
        Reactive.dependsOn(root.repair.lastOutputs)
        return root.repair.suggestedOutputPath(root.repair.currentFileId, kind)
    }

    function folderOf(path) {
        return path.substring(0, path.lastIndexOf("/"))
    }

    function fileName(path) {
        return path.substring(path.lastIndexOf("/") + 1)
    }

    function operationTitle(kind) {
        switch (kind) {
        case "frames": return qsTr("Saving stills")
        case "rebuild": return qsTr("Rebuilding clip")
        case "trim": return qsTr("Saving clean part")
        }
        return ""
    }

    Connections {
        target: root.repair
        function onCurrentChanged() {
            root.framesPath = ""
            root.rebuildPath = ""
            root.trimPath = ""
        }
    }

    component OutputCard: Rectangle {
        id: card
        default property alias body: cardColumn.data
        property string title: ""
        property string description: ""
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
            spacing: Theme.spacingSm

            ThemedLabel {
                width: parent.width
                tone: "default"
                size: "sm"
                font.weight: Font.Medium
                text: card.title
            }
            ThemedLabel {
                width: parent.width
                text: card.description
            }
        }
    }

    // Where an output goes, and a button to send it elsewhere (desktop only).
    component TargetRow: Item {
        id: target
        property string path: ""
        signal changeRequested()
        width: parent ? parent.width : 0
        height: Theme.controlHeight
        visible: !root.compact

        ThemedLabel {
            anchors.left: parent.left
            anchors.right: changeButton.left
            anchors.rightMargin: Theme.spacingSm
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.NoWrap
            elide: Text.ElideMiddle
            text: target.path
        }
        ThemedButton {
            id: changeButton
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            glyph: Theme.icons.folder
            text: qsTr("Change…")
            onClicked: target.changeRequested()
        }
    }

    AssetsPanelHeader {
        id: header
        width: parent.width
        height: Theme.panelHeaderHeight
        title: qsTr("Save")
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

            ThemedLabel {
                width: parent.width
                visible: root.report.state !== "done"
                text: root.report.state === "scanning" ? qsTr("Saving is available once the check finishes.")
                                                       : qsTr("Check the file first to see what can be saved.")
            }

            // Progress and result of the running or last export.
            Rectangle {
                width: parent.width
                height: progressColumn.implicitHeight + 2 * Theme.spacingMd
                visible: root.repair.operationBusy
                radius: Theme.c.mediaRepair.cardRadius
                color: Theme.c.mediaRepair.cardBackground
                border.width: Theme.c.mediaRepair.cardBorderWidth
                border.color: Theme.c.mediaRepair.rowSelectedBorder

                Column {
                    id: progressColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: Theme.spacingMd
                    spacing: Theme.spacingSm

                    ThemedLabel {
                        width: parent.width
                        tone: "default"
                        text: root.operationTitle(root.repair.operationKind)
                    }
                    ThemedProgressBar {
                        width: parent.width
                        barHeight: Theme.spacingXs
                        value: root.repair.operationProgress
                    }
                    Item {
                        width: parent.width
                        height: cancelButton.height
                        ThemedLabel {
                            anchors.left: parent.left
                            anchors.right: cancelButton.left
                            anchors.verticalCenter: parent.verticalCenter
                            wrapMode: Text.NoWrap
                            elide: Text.ElideRight
                            text: root.repair.operationStatus
                        }
                        ThemedButton {
                            id: cancelButton
                            anchors.right: parent.right
                            variant: "secondary"
                            text: qsTr("Cancel")
                            onClicked: root.repair.cancelOperation()
                        }
                    }
                }
            }

            Item {
                width: parent.width
                height: Math.max(doneLabel.implicitHeight, showButton.height)
                visible: !root.repair.operationBusy && root.repair.lastOutputs.length > 0

                ThemedLabel {
                    id: doneLabel
                    anchors.left: parent.left
                    anchors.right: showButton.visible ? showButton.left : parent.right
                    anchors.rightMargin: Theme.spacingSm
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.c.mediaRepair.success
                    text: root.repair.lastOutputs.length === 1
                          ? qsTr("Saved %1").arg(root.fileName(root.repair.lastOutputs[0]))
                          : qsTr("Saved %n file(s)", "", root.repair.lastOutputs.length)
                }
                ThemedButton {
                    id: showButton
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !root.compact
                    variant: "ghost"
                    glyph: Theme.icons.folder
                    text: qsTr("Show in folder")
                    onClicked: Qt.openUrlExternally("file://" + root.folderOf(root.repair.lastOutputs[0]))
                }
            }

            ThemedLabel {
                width: parent.width
                visible: root.repair.lastError.length > 0
                color: Theme.c.mediaRepair.error
                text: root.repair.lastError
            }

            OutputCard {
                title: qsTr("Trim to the clean part")
                description: root.report.canTrim
                             ? qsTr("Copies %1 – %2 without re-encoding, sound included.")
                               .arg(qsTr("%1 s").arg(Number(root.report.cleanInSeconds).toFixed(2)))
                               .arg(qsTr("%1 s").arg(Number(root.report.cleanOutSeconds).toFixed(2)))
                             : qsTr("For files that still open: copies the longest stretch that decodes cleanly.")
                visible: !root.report.carved

                TargetRow {
                    path: root.trimPath.length > 0 ? root.trimPath : root.suggested("trim")
                    onChangeRequested: {
                        const url = FileDialogs.saveFile(qsTr("Save Clean Part"), [qsTr("Video (*.mp4 *.mov)")],
                                                         root.fileName(root.suggested("trim")))
                        if (url && url.toString() !== "")
                            root.trimPath = url.toString()
                    }
                }
                ThemedButton {
                    variant: "primary"
                    glyph: Theme.icons.scissors
                    text: qsTr("Save clean part")
                    enabled: root.idle && root.report.canTrim
                    onClicked: root.repair.trimToClean(root.repair.currentFileId, root.trimPath, importCheck.checked)
                }
            }

            OutputCard {
                title: qsTr("Rebuild clip")
                description: qsTr("Makes a new video from the frames found in the raw data. Sound is not included.")
                visible: root.report.carved

                TargetRow {
                    path: root.rebuildPath.length > 0 ? root.rebuildPath : root.suggested("rebuild")
                    onChangeRequested: {
                        const url = FileDialogs.saveFile(qsTr("Save Rebuilt Clip"), [qsTr("MP4 video (*.mp4)")],
                                                         root.fileName(root.suggested("rebuild")))
                        if (url && url.toString() !== "")
                            root.rebuildPath = url.toString()
                    }
                }
                ThemedButton {
                    variant: "primary"
                    glyph: Theme.icons.film
                    text: qsTr("Rebuild clip")
                    enabled: root.idle && root.report.canRebuild
                    onClicked: root.repair.rebuildClip(root.repair.currentFileId, root.rebuildPath, 0, importCheck.checked)
                }
            }

            OutputCard {
                title: qsTr("Save stills")
                description: qsTr("Saves frames as images, one file per frame.")

                Flow {
                    width: parent.width
                    spacing: Theme.spacingSm

                    ThemedChip {
                        text: "PNG"
                        selected: root.stillFormat === "png"
                        onClicked: root.stillFormat = "png"
                    }
                    ThemedChip {
                        text: "JPEG"
                        selected: root.stillFormat === "jpg"
                        onClicked: root.stillFormat = "jpg"
                    }
                }
                ThemedCheckBox {
                    id: keysOnly
                    text: qsTr("Keyframes only")
                    tooltip: qsTr("Keyframes are the sharpest frames and need nothing before them to decode")
                }
                TargetRow {
                    path: root.framesPath.length > 0 ? root.framesPath : root.suggested("frames")
                    onChangeRequested: {
                        const url = FileDialogs.openDirectory(qsTr("Save Stills To"))
                        if (url && url.toString() !== "")
                            root.framesPath = url.toString()
                    }
                }
                ThemedButton {
                    variant: root.report.carved || root.report.canTrim ? "secondary" : "primary"
                    glyph: Theme.icons.image
                    text: qsTr("Save stills")
                    enabled: root.idle && root.report.canExportFrames
                    onClicked: root.repair.exportFrames(root.repair.currentFileId, root.framesPath, 0, -1,
                                                        keysOnly.checked, root.stillFormat, importCheck.checked)
                }
            }

            ThemedCheckBox {
                id: importCheck
                checked: true
                text: qsTr("Add what is saved to the media bin")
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
        glyph: Theme.icons.save
        title: qsTr("No file selected")
        hint: qsTr("Pick a file in the Files panel to save what can be recovered from it.")
    }
}
