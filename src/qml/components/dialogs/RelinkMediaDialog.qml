pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Drift

ThemedDialog {
    id: root

    // Optional override model used by RelinkMediaDialog_Preview.qml so previews do not mutate bin state.
    property var previewModel: null
    property bool showPrefixRemap: false
    property bool matchTranscoded: false
    property bool ignoreSize: false

    readonly property var activeModel: root.previewModel ? root.previewModel : EditorState.bin.relinkModel
    readonly property int rowCount: root.activeModel ? root.activeModel.count : 0
    readonly property int resolvedCount: root.activeModel ? root.activeModel.resolvedCount : 0

    title: qsTr("Relink missing media")
    preferredWidth: Theme.dialogWidthLg
    showAccept: false
    rejectText: qsTr("Keep offline")

    function openDialog(): void {
        EditorState.bin.cancelRelinkScan()
        EditorState.bin.loadMissingForRelink()
        if (oldPrefixField.text === "")
            oldPrefixField.text = EditorState.bin.relinkModel.defaultOldPrefix()
        open()
    }

    function applySelected(): void {
        const reply = EditorState.bin.applySelectedRelinks()
        if (!reply.ok) {
            Toasts.warning(reply.detail || reply.error)
            return
        }
        const msg = reply.still_missing_n > 0
                  ? qsTr("Relinked %n file(s), %1 still missing", "", reply.n).arg(reply.still_missing_n)
                  : qsTr("Relinked %n file(s)", "", reply.n)
        Toasts.success(msg)
        if (reply.still_missing_n === 0)
            root.close()
    }

    onClosed: EditorState.bin.cancelRelinkScan()

    Connections {
        target: EditorState.bin

        function onRelinkScanFinished(report, cancelled) {
            if (cancelled)
                return
            if (!report.ok) {
                Toasts.warning(report.detail || report.error)
                return
            }
            EditorState.bin.applyRelinkReportToModel(report)
        }
    }

    contentItem: ColumnLayout {
        width: parent ? parent.width : Theme.dialogWidthLg
        spacing: Theme.spacingMd

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            ThemedButton {
                variant: "secondary"
                glyph: Theme.icons.folder
                text: qsTr("Search folder…")
                enabled: !EditorState.bin.relinkScanning && FileDialogs.supportsDirectoryPicker() && root.rowCount > 0
                tooltip: qsTr("Search a folder and its subfolders recursively for missing media")
                onClicked: {
                    const url = FileDialogs.openDirectory(qsTr("Search folder for missing media"))
                    if (url && url.toString() !== "")
                        EditorState.bin.startRelinkScan(url, root.matchTranscoded, root.ignoreSize)
                }
            }

            ThemedToggleButton {
                text: qsTr("Prefix remap")
                checked: root.showPrefixRemap
                tooltip: qsTr("Replace an old drive or folder prefix across all missing files")
                onClicked: root.showPrefixRemap = !root.showPrefixRemap
            }

            ThemedCheckBox {
                text: qsTr("Match transcoded")
                checked: root.matchTranscoded
                tooltip: qsTr("Match files with the same name but a different media extension (e.g. .avi to .mov)")
                onToggled: root.matchTranscoded = checked
            }

            ThemedCheckBox {
                text: qsTr("Ignore size")
                checked: root.ignoreSize
                tooltip: qsTr("Allow matches whose file size differs from the original")
                onToggled: root.ignoreSize = checked
            }

            Item { Layout.fillWidth: true }
        }

        Rectangle {
            Layout.fillWidth: true
            visible: root.showPrefixRemap
            color: Theme.c.interchange.panelBackground
            border.width: Theme.c.interchange.borderWidth
            border.color: Theme.c.interchange.panelBorder
            radius: Theme.radiusMd
            implicitHeight: prefixGrid.implicitHeight + Theme.spacingMd * 2

            RowLayout {
                id: prefixGrid
                anchors.fill: parent
                anchors.margins: Theme.spacingMd
                spacing: Theme.spacingSm

                ThemedTextField {
                    id: oldPrefixField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Old folder (e.g. D:/Footage)")
                }

                ThemedLabel {
                    text: "→"
                    tone: "muted"
                }

                ThemedTextField {
                    id: newPrefixField
                    Layout.fillWidth: true
                    placeholderText: qsTr("New folder (e.g. /mnt/Jellyfish/Footage)")
                }

                ThemedButton {
                    variant: "secondary"
                    text: qsTr("Browse…")
                    visible: FileDialogs.supportsDirectoryPicker()
                    onClicked: {
                        const url = FileDialogs.openDirectory(qsTr("New folder"))
                        if (url && url.toString() !== "") {
                            newPrefixField.text = decodeURIComponent(url.toString())
                                                      .replace(/^file:\/\/\/(?=[A-Za-z]:)/, "")
                                                      .replace(/^file:\/\//, "")
                        }
                    }
                }

                ThemedButton {
                    variant: "secondary"
                    text: qsTr("Match")
                    enabled: oldPrefixField.text.trim() !== "" && newPrefixField.text.trim() !== ""
                    onClicked: {
                        const reply = EditorState.bin.relinkFolder(oldPrefixField.text, newPrefixField.text, true)
                        if (!reply.ok)
                            Toasts.warning(reply.detail || reply.error)
                        else
                            EditorState.bin.applyRelinkReportToModel(reply)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: EditorState.bin.relinkScanning
            spacing: Theme.spacingSm

            ThemedLabel {
                Layout.fillWidth: true
                tone: "muted"
                size: "xs"
                wrapMode: Text.NoWrap
                elide: Text.ElideRight
                text: qsTr("Scanning… %1 files checked, %2 matched")
                          .arg(EditorState.bin.relinkScanFiles)
                          .arg(EditorState.bin.relinkScanMatched)
            }

            ThemedButton {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: EditorState.bin.cancelRelinkScan()
            }
        }

        ThemedLabel {
            Layout.fillWidth: true
            tone: "muted"
            size: "xs"
            text: qsTr("%n missing", "", root.rowCount)
                  + "  ·  " + qsTr("%1 ready to relink").arg(root.resolvedCount)
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.dialogWidthSm * 0.8
            color: Theme.c.interchange.panelBackground
            border.width: Theme.c.interchange.borderWidth
            border.color: Theme.c.interchange.panelBorder
            radius: Theme.radiusMd

            ThemedLabel {
                anchors.centerIn: parent
                visible: root.rowCount === 0
                tone: "muted"
                size: "sm"
                text: qsTr("All project media is online.")
            }

            ListView {
                id: missingList
                anchors.fill: parent
                anchors.margins: Theme.spacingXs
                visible: root.rowCount > 0
                clip: true
                spacing: Theme.spacingXs
                model: root.activeModel
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: AppScrollBar {}

                delegate: Rectangle {
                    id: rowCard

                    required property string name
                    required property string oldPath
                    required property string newPath
                    required property var candidates
                    required property string reason
                    required property int index

                    readonly property bool isResolved: rowCard.newPath !== ""
                    readonly property var candidateList: rowCard.candidates || []
                    readonly property bool isAmbiguous: !rowCard.isResolved && rowCard.candidateList.length > 1

                    width: missingList.width
                    height: Theme.controlHeight + Theme.spacingLg
                    radius: Theme.radiusSm
                    color: rowHover.hovered ? Theme.c.interchange.itemHover : "transparent"

                    HoverHandler { id: rowHover }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.spacingMd
                        anchors.rightMargin: Theme.spacingSm
                        spacing: Theme.spacingMd

                        Rectangle {
                            width: 8
                            height: 8
                            radius: 4
                            Layout.alignment: Qt.AlignVCenter
                            color: rowCard.isResolved ? Theme.constructive
                                   : rowCard.isAmbiguous ? Theme.warning : Theme.destructive
                        }

                        ColumnLayout {
                            Layout.preferredWidth: 240
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 2

                            ThemedLabel {
                                Layout.fillWidth: true
                                tone: "default"
                                size: "sm"
                                font.weight: Font.Medium
                                wrapMode: Text.NoWrap
                                elide: Text.ElideRight
                                text: rowCard.name || rowCard.oldPath
                            }

                            ThemedLabel {
                                Layout.fillWidth: true
                                tone: "muted"
                                size: "xs"
                                wrapMode: Text.NoWrap
                                elide: Text.ElideMiddle
                                text: rowCard.oldPath
                            }

                            HoverHandler { id: oldPathHover }

                            ThemedToolTip {
                                visible: oldPathHover.hovered
                                text: rowCard.oldPath
                                      + (rowCard.reason ? "\n" + rowCard.reason : "")
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ThemedComboBox {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                visible: !rowCard.isResolved && rowCard.candidateList.length > 1
                                model: [qsTr("Select match…")].concat(rowCard.candidateList)
                                currentIndex: 0
                                onActivated: (idx) => {
                                    if (idx > 0)
                                        EditorState.bin.setRelinkRowTarget(rowCard.oldPath, rowCard.candidateList[idx - 1])
                                }
                            }

                            RowLayout {
                                anchors.fill: parent
                                visible: rowCard.isResolved
                                spacing: Theme.spacingXs

                                Text {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    text: rowCard.newPath
                                    color: Theme.constructive
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontSizeXs
                                    elide: Text.ElideMiddle

                                    HoverHandler { id: newPathHover }

                                    ThemedToolTip {
                                        visible: newPathHover.hovered
                                        text: rowCard.newPath
                                    }
                                }

                                IconButton {
                                    glyph: Theme.icons.x
                                    tooltip: qsTr("Clear match")
                                    onClicked: EditorState.bin.setRelinkRowTarget(rowCard.oldPath, "")
                                }
                            }

                            ThemedLabel {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                visible: !rowCard.isResolved && rowCard.candidateList.length <= 1
                                tone: "muted"
                                size: "xs"
                                wrapMode: Text.NoWrap
                                elide: Text.ElideRight
                                text: rowCard.reason || qsTr("Not found")
                            }
                        }

                        IconButton {
                            Layout.alignment: Qt.AlignVCenter
                            glyph: Theme.icons.folder
                            tooltip: qsTr("Locate file manually (also checks sibling files in the same folder)")
                            onClicked: {
                                const url = FileDialogs.openFile(qsTr("Locate %1").arg(rowCard.name || ""), [])
                                if (url && url.toString() !== "") {
                                    const found = EditorState.bin.probeRelinkCandidatesForFile(
                                        rowCard.oldPath, url, root.matchTranscoded, root.ignoreSize)
                                    EditorState.bin.applyRelinkMapToModel(found)
                                }
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingMd

            Item { Layout.fillWidth: true }

            ThemedButton {
                variant: "primary"
                enabled: root.resolvedCount > 0 && !EditorState.bin.relinkScanning
                text: root.resolvedCount > 0 ? qsTr("Relink %n file(s)", "", root.resolvedCount) : qsTr("Relink")
                onClicked: root.applySelected()
            }
        }
    }
}
