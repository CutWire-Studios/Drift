pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Drift

ThemedDialog {
    id: root

    property var rows: []
    property bool showPrefixRemap: false
    property bool matchTranscoded: false
    property bool ignoreSize: false

    readonly property int resolvedCount: {
        let n = 0
        for (let i = 0; i < root.rows.length; ++i) {
            if (root.rows[i].newPath !== "")
                ++n
        }
        return n
    }

    title: qsTr("Relink missing media")
    preferredWidth: 780
    showAccept: false
    rejectText: qsTr("Keep offline")

    function reloadMissing(): void {
        const missing = EditorState.bin.missingMedia()
        const list = missing.ok ? missing.missing : []
        const next = []
        for (let i = 0; i < list.length; ++i) {
            const m = list[i]
            next.push({
                asset: m.asset,
                name: m.name,
                oldPath: m.path,
                clips: m.clips,
                newPath: "",
                candidates: [],
                reason: ""
            })
        }
        root.rows = next
        if (next.length > 0 && oldPrefixField.text === "") {
            const norm = next[0].oldPath.replace(/\\/g, "/")
            const slash = norm.lastIndexOf("/")
            oldPrefixField.text = slash >= 0 ? norm.substring(0, slash) : ""
        }
    }

    function openDialog(): void {
        EditorState.bin.cancelRelinkScan()
        root.reloadMissing()
        open()
    }

    function setRowTarget(oldPath: string, newPath: string): void {
        const next = root.rows.slice()
        for (let i = 0; i < next.length; ++i) {
            if (next[i].oldPath === oldPath) {
                next[i] = Object.assign({}, next[i], { newPath: newPath })
                break
            }
        }
        root.rows = next
    }

    function applyReportMatches(report: var): void {
        const relinkedMap = {}
        const relinked = report.relinked || []
        for (let i = 0; i < relinked.length; ++i)
            relinkedMap[relinked[i].from] = relinked[i].to

        const missMap = {}
        const miss = report.still_missing || []
        for (let i = 0; i < miss.length; ++i)
            missMap[miss[i].path] = miss[i]

        const next = root.rows.slice()
        for (let i = 0; i < next.length; ++i) {
            const r = next[i]
            if (relinkedMap[r.oldPath]) {
                next[i] = Object.assign({}, r, {
                    newPath: relinkedMap[r.oldPath],
                    candidates: [],
                    reason: ""
                })
            } else if (missMap[r.oldPath]) {
                const m = missMap[r.oldPath]
                next[i] = Object.assign({}, r, {
                    candidates: m.candidates || [],
                    reason: m.reason || ""
                })
            }
        }
        root.rows = next
    }

    function applyMapUpdates(map: var): void {
        const next = root.rows.slice()
        for (let i = 0; i < next.length; ++i) {
            const p = next[i].oldPath
            if (map[p]) {
                next[i] = Object.assign({}, next[i], {
                    newPath: map[p],
                    candidates: [],
                    reason: ""
                })
            }
        }
        root.rows = next
    }

    function applySelected(): void {
        const remap = {}
        for (let i = 0; i < root.rows.length; ++i) {
            if (root.rows[i].newPath !== "")
                remap[root.rows[i].oldPath] = root.rows[i].newPath
        }
        const reply = EditorState.bin.applyRelinkMap(remap)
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
        else
            root.reloadMissing()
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
            root.applyReportMatches(report)
        }
    }

    contentItem: ColumnLayout {
        width: parent ? parent.width : 740
        spacing: Theme.spacingMd

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            ThemedButton {
                variant: "secondary"
                glyph: Theme.icons.folder
                text: qsTr("Search folder…")
                enabled: !EditorState.bin.relinkScanning && FileDialogs.supportsDirectoryPicker() && root.rows.length > 0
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
                            root.applyReportMatches(reply)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: EditorState.bin.relinkScanning
            spacing: Theme.spacingSm

            Text {
                Layout.fillWidth: true
                text: qsTr("Scanning… %1 files checked, %2 matched")
                          .arg(EditorState.bin.relinkScanFiles)
                          .arg(EditorState.bin.relinkScanMatched)
                color: Theme.mutedForeground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
                elide: Text.ElideRight
            }

            ThemedButton {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: EditorState.bin.cancelRelinkScan()
            }
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("%n missing", "", root.rows.length)
                  + "  ·  " + qsTr("%1 ready to relink").arg(root.resolvedCount)
            color: Theme.mutedForeground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 300
            color: Theme.c.interchange.panelBackground
            border.width: Theme.c.interchange.borderWidth
            border.color: Theme.c.interchange.panelBorder
            radius: Theme.radiusMd

            Text {
                anchors.centerIn: parent
                visible: root.rows.length === 0
                text: qsTr("All project media is online.")
                color: Theme.mutedForeground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }

            ListView {
                id: missingList
                anchors.fill: parent
                anchors.margins: Theme.spacingXs
                visible: root.rows.length > 0
                clip: true
                spacing: Theme.spacingXs
                model: root.rows
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: AppScrollBar {}

                delegate: Rectangle {
                    id: rowCard

                    required property var modelData
                    required property int index

                    readonly property bool isResolved: rowCard.modelData.newPath !== ""
                    readonly property bool isAmbiguous: !rowCard.isResolved && (rowCard.modelData.candidates || []).length > 1

                    width: missingList.width
                    height: 46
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

                            Text {
                                Layout.fillWidth: true
                                text: rowCard.modelData.name || rowCard.modelData.oldPath
                                color: Theme.foreground
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSizeSm
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: rowCard.modelData.oldPath
                                color: Theme.mutedForeground
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSizeXs
                                elide: Text.ElideMiddle
                            }

                            HoverHandler { id: oldPathHover }

                            ThemedToolTip {
                                visible: oldPathHover.hovered
                                text: rowCard.modelData.oldPath
                                      + (rowCard.modelData.reason ? "\n" + rowCard.modelData.reason : "")
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ThemedComboBox {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                visible: !rowCard.isResolved && (rowCard.modelData.candidates || []).length > 1
                                model: [qsTr("Select match…")].concat(rowCard.modelData.candidates || [])
                                currentIndex: 0
                                onActivated: (idx) => {
                                    if (idx > 0)
                                        root.setRowTarget(rowCard.modelData.oldPath, rowCard.modelData.candidates[idx - 1])
                                }
                            }

                            RowLayout {
                                anchors.fill: parent
                                visible: rowCard.isResolved
                                spacing: Theme.spacingXs

                                Text {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    text: rowCard.modelData.newPath
                                    color: Theme.constructive
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontSizeXs
                                    elide: Text.ElideMiddle

                                    HoverHandler { id: newPathHover }

                                    ThemedToolTip {
                                        visible: newPathHover.hovered
                                        text: rowCard.modelData.newPath
                                    }
                                }

                                IconButton {
                                    glyph: Theme.icons.x
                                    tooltip: qsTr("Clear match")
                                    onClicked: root.setRowTarget(rowCard.modelData.oldPath, "")
                                }
                            }

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                visible: !rowCard.isResolved && (rowCard.modelData.candidates || []).length <= 1
                                text: rowCard.modelData.reason || qsTr("Not found")
                                color: Theme.mutedForeground
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSizeXs
                                elide: Text.ElideRight
                            }
                        }

                        IconButton {
                            Layout.alignment: Qt.AlignVCenter
                            glyph: Theme.icons.folder
                            tooltip: qsTr("Locate file manually (also checks sibling files in the same folder)")
                            onClicked: {
                                const url = FileDialogs.openFile(qsTr("Locate %1").arg(rowCard.modelData.name || ""), [])
                                if (url && url.toString() !== "") {
                                    const found = EditorState.bin.probeRelinkCandidatesForFile(
                                        rowCard.modelData.oldPath, url, root.matchTranscoded, root.ignoreSize)
                                    root.applyMapUpdates(found)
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
