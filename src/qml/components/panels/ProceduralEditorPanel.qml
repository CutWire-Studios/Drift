pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// Source editor for a Procedural 3D package: procedural.json, main.lua, every shader and .glsl file,
// plus the list of its images and models. It opens
// the package of the selected procedural clip. Apply (Ctrl+S) validates and installs through the
// same service the MCP tools use; the result lands in the Procedural console.
PanelFrame {
    id: root
    SearchAnchor {
        searchId: "procedural-editor"
        title: qsTr("3D scene code editor")
        keywords: "lua glsl shader script procedural 3d scene code edit apply"
    }

    property bool shown: true
    property string currentFile: "main.lua"
    property bool loading: false
    property bool creating: false
    property string pendingOpen: ""
    // The package whose library copy differs, while asking whether to replace it.
    property string pendingLibrary: ""
    property var packages: EditorState.proceduralPackages()

    readonly property clipView clipData: EditorState.selectedClipData
    readonly property string selectedPackage: clipData.kind === "procedural" ? clipData.procedural.packageId : ""
    readonly property bool hasPackage: ProceduralEditor.packageId.length > 0
    readonly property bool editable: hasPackage && !ProceduralEditor.readOnly
    // The open file is written by the scene graph.
    readonly property bool fromGraph: ProceduralEditor.graphScene && currentFile === "main.lua"
    readonly property int packageIndex: {
        for (let i = 0; i < packages.length; ++i) {
            if (packages[i].id === ProceduralEditor.packageId)
                return i
        }
        return -1
    }

    // While the graph panel edits this package, its script is newer than the installed one.
    readonly property bool liveFromGraph: fromGraph && SceneGraph.packageId === ProceduralEditor.packageId

    function loadFile() {
        const wanted = liveFromGraph ? SceneGraph.lua : ProceduralEditor.text(root.currentFile)
        if (editor.text === wanted)
            return
        loading = true
        editor.text = wanted
        loading = false
    }

    function requestOpen(id) {
        if (id.length === 0 || id === ProceduralEditor.packageId)
            return
        if (ProceduralEditor.dirty)
            pendingOpen = id
        else
            ProceduralEditor.open(id)
    }

    function applyEdits() {
        if (editable)
            ProceduralEditor.apply()
    }

    function saveToLibrary() {
        if (ProceduralEditor.saveToLibrary() === "exists")
            pendingLibrary = ProceduralEditor.packageId
    }

    function importFile() {
        const url = FileDialogs.openFile(qsTr("Import file"),
                                         [FileDialogs.extensionFilter(qsTr("Images and models (%1)"),
                                                                      ["png", "jpg", "jpeg", "webp", "glb"])])
        if (url.toString().length > 0)
            ProceduralEditor.importAsset(url)
    }

    function finishAddFile(added, file) {
        if (!added)
            return
        root.currentFile = file
        newFileName.text = ""
        newFileRow.visible = false
    }

    function createPackage() {
        if (ProceduralEditor.createNew(nameField.text).length > 0) {
            creating = false
            nameField.text = ""
        }
    }

    onSelectedPackageChanged: requestOpen(selectedPackage)
    onLiveFromGraphChanged: loadFile()
    Component.onCompleted: {
        SceneGraph.watch(root)
        requestOpen(selectedPackage)
        loadFile()
    }
    onCurrentFileChanged: loadFile()

    Connections {
        target: SceneGraph
        function onLuaChanged() { root.loadFile() }
    }

    Connections {
        target: ProceduralEditor

        function onPackageChanged() {
            root.pendingLibrary = ""
            if (!ProceduralEditor.fileNames.includes(root.currentFile))
                root.currentFile = "main.lua"
            root.loadFile()
        }

        function onCatalogChanged() {
            root.packages = EditorState.proceduralPackages()
        }
    }

    Item {
        id: toolbar
        width: parent.width
        height: toolbarFlow.height + Theme.spacingMd * 2

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: Theme.c.proceduralEditorPanel.borderWidth
            color: Theme.c.proceduralEditorPanel.border
        }

        Flow {
            id: toolbarFlow
            x: Theme.spacingMd
            y: Theme.spacingMd
            width: parent.width - Theme.spacingMd * 2
            spacing: Theme.spacingXs

            ThemedComboBox {
                width: Math.max(160, Math.min(240, widestContentWidth + Theme.spacingLg))
                model: root.packages.map(p => p.id.startsWith("user.") ? p.name : qsTr("%1 (read-only)").arg(p.name))
                currentIndex: root.packageIndex
                displayText: root.packageIndex < 0 ? qsTr("Pick a package") : currentText
                tooltip: qsTr("The package to edit. Selecting a 3D scene opens its package.")
                onActivated: root.requestOpen(root.packages[currentIndex].id)
            }

            ThemedButton {
                text: qsTr("New")
                glyph: Theme.icons.plus
                enabled: !ProceduralEditor.dirty
                tooltip: ProceduralEditor.dirty ? qsTr("Apply or revert your edits first")
                                                : qsTr("Create a minimal 3D scene package")
                onClicked: root.creating = !root.creating
                SearchAnchor {
                    searchId: "procedural-new"
                    title: qsTr("New 3D scene package")
                    keywords: "create template lua shader procedural"
                }
            }

            ThemedButton {
                visible: ProceduralEditor.readOnly
                text: qsTr("Duplicate to edit")
                glyph: Theme.icons.copy
                variant: "primary"
                tooltip: qsTr("Copy this package to your own 3D scene packages and edit the copy")
                onClicked: ProceduralEditor.duplicate()
                SearchAnchor {
                    searchId: "procedural-duplicate"
                    title: qsTr("Duplicate 3D scene package to edit")
                    keywords: "copy fork bundled read-only procedural"
                }
            }

            ThemedButton {
                visible: !ProceduralEditor.readOnly
                text: qsTr("Apply")
                variant: "primary"
                enabled: root.editable
                tooltip: qsTr("Validate and install the package, then refresh the preview (Ctrl+S)")
                onClicked: root.applyEdits()
                SearchAnchor {
                    searchId: "procedural-apply"
                    title: qsTr("Apply 3D scene code")
                    keywords: "save run validate install ctrl+s procedural"
                }
            }

            ThemedButton {
                visible: ProceduralEditor.graphScene && !ProceduralEditor.readOnly
                text: qsTr("Convert to script")
                tooltip: qsTr("Edit the code by hand. The node graph is deleted.")
                onClicked: SceneGraph.askConvert(ProceduralEditor.packageId)
                SearchAnchor {
                    searchId: "procedural-convert"
                    title: qsTr("Convert 3D scene graph to script")
                    keywords: "nodes code lua edit by hand procedural"
                }
            }

            ThemedButton {
                text: qsTr("Check")
                enabled: root.hasPackage
                tooltip: qsTr("Validate the edits without installing them")
                onClicked: ProceduralEditor.check()
            }

            ThemedButton {
                text: qsTr("Revert")
                enabled: ProceduralEditor.dirty
                tooltip: qsTr("Discard edits and reload the package from disk")
                onClicked: ProceduralEditor.revert()
            }

            ThemedButton {
                text: qsTr("Add clip")
                glyph: Theme.icons.plus
                enabled: root.hasPackage
                tooltip: qsTr("Add a clip using this package at the playhead")
                onClicked: EditorState.addProceduralClip(ProceduralEditor.packageId, -1, -1, ({}))
            }

            ThemedButton {
                visible: root.editable
                text: qsTr("Save to library")
                enabled: !ProceduralEditor.dirty
                tooltip: ProceduralEditor.dirty ? qsTr("Apply or revert your edits first")
                                                : qsTr("Copy this package from the project to your library, so other projects can use it")
                onClicked: root.saveToLibrary()
                SearchAnchor {
                    searchId: "procedural-save-library"
                    title: qsTr("Save 3D scene package to library")
                    keywords: "reuse share export package other projects procedural"
                }
            }
        }
    }

    SceneStateBanners {
        id: sceneBanners
        anchors.top: toolbar.bottom
        width: parent.width
        visible: SceneGraph.packageId === ProceduralEditor.packageId
        height: visible ? implicitHeight : 0
    }

    Rectangle {
        id: banner
        readonly property bool confirming: root.pendingOpen.length > 0
        readonly property bool replacing: !confirming && root.pendingLibrary.length > 0
        readonly property bool naming: !confirming && !replacing && root.creating
        visible: confirming || replacing || naming
        anchors.top: sceneBanners.bottom
        width: parent.width
        height: visible ? bannerRow.height + Theme.spacingMd * 2 : 0
        color: Theme.c.proceduralEditorPanel.bannerBackground

        Flow {
            id: bannerRow
            x: Theme.spacingMd
            y: Theme.spacingMd
            width: parent.width - Theme.spacingMd * 2
            spacing: Theme.spacingXs

            Text {
                visible: banner.confirming
                height: Theme.controlHeightSm
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Discard unapplied edits?")
                color: Theme.c.proceduralEditorPanel.bannerForeground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }
            ThemedButton {
                visible: banner.confirming
                text: qsTr("Discard")
                onClicked: {
                    const id = root.pendingOpen
                    root.pendingOpen = ""
                    ProceduralEditor.open(id)
                }
            }
            ThemedButton {
                visible: banner.confirming
                text: qsTr("Keep editing")
                onClicked: root.pendingOpen = ""
            }

            Text {
                visible: banner.replacing
                height: Theme.controlHeightSm
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Your library has a different version of this package. Replace it?")
                color: Theme.c.proceduralEditorPanel.bannerForeground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }
            ThemedButton {
                visible: banner.replacing
                text: qsTr("Replace")
                onClicked: {
                    root.pendingLibrary = ""
                    ProceduralEditor.saveToLibrary(true)
                }
            }
            ThemedButton {
                visible: banner.replacing
                text: qsTr("Cancel")
                onClicked: root.pendingLibrary = ""
            }

            ThemedTextField {
                id: nameField
                visible: banner.naming
                width: 200
                placeholderText: qsTr("Package name")
                onAccepted: root.createPackage()
            }
            ThemedButton {
                visible: banner.naming
                text: qsTr("Create")
                variant: "primary"
                enabled: nameField.text.trim().length > 0
                onClicked: root.createPackage()
            }
            ThemedButton {
                visible: banner.naming
                text: qsTr("Cancel")
                onClicked: root.creating = false
            }
        }
    }

    Item {
        id: tabs
        visible: root.hasPackage
        anchors.top: banner.bottom
        width: parent.width
        height: visible ? tabFlow.height + Theme.spacingXs * 2
                          + (assetFlow.visible ? assetFlow.height + Theme.spacingXs : 0) : 0

        Flow {
            id: tabFlow
            x: Theme.spacingMd
            y: Theme.spacingXs
            width: parent.width - Theme.spacingMd * 2
            spacing: Theme.spacingXs

            Repeater {
                model: ProceduralEditor.fileNames
                delegate: ThemedToggleButton {
                    required property string modelData
                    text: modelData
                    checked: root.currentFile === modelData
                    onClicked: root.currentFile = modelData
                }
            }

            ThemedButton {
                visible: root.editable
                glyph: Theme.icons.plus
                tooltip: qsTr("Add a shader pair or include file")
                onClicked: newFileRow.visible = !newFileRow.visible
            }

            Flow {
                id: newFileRow
                visible: false
                width: Math.min(implicitWidth, parent.width)
                spacing: Theme.spacingXs

                ThemedTextField {
                    id: newFileName
                    width: 140
                    placeholderText: qsTr("File name")
                    onAccepted: {
                        if (addShader.enabled)
                            addShader.clicked()
                    }
                }
                ThemedButton {
                    id: addShader
                    text: qsTr("Add shader")
                    tooltip: qsTr("Add a .vert and .frag pair")
                    enabled: newFileName.text.trim().length > 0
                    onClicked: {
                        const name = newFileName.text.trim()
                        root.finishAddFile(ProceduralEditor.addShaderPair(name), name + ".frag")
                    }
                }
                ThemedButton {
                    text: qsTr("Add include")
                    tooltip: qsTr("Add a .glsl file that shaders can #include")
                    enabled: newFileName.text.trim().length > 0
                    onClicked: {
                        const name = newFileName.text.trim()
                        root.finishAddFile(ProceduralEditor.addIncludeFile(name), name + ".glsl")
                    }
                }
            }
        }

        Flow {
            id: assetFlow
            x: Theme.spacingMd
            anchors.top: tabFlow.bottom
            anchors.topMargin: Theme.spacingXs
            width: parent.width - Theme.spacingMd * 2
            spacing: Theme.spacingXs
            visible: root.editable || ProceduralEditor.assets.length > 0

            Text {
                height: Theme.controlHeight
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Assets")
                color: Theme.c.proceduralEditorPanel.gutterForeground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
            }

            Repeater {
                model: ProceduralEditor.assets
                delegate: Rectangle {
                    id: chip
                    required property var modelData
                    width: chipRow.width + Theme.spacingMd
                    height: Theme.controlHeight
                    radius: Theme.c.themedButton.radius
                    color: Theme.c.proceduralEditorPanel.bannerBackground

                    Row {
                        id: chipRow
                        x: Theme.spacingMd
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.spacingXs

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, assetFlow.width - Theme.iconButtonSize - Theme.spacing3xl)
                            elide: Text.ElideMiddle
                            text: qsTr("%1 · %2").arg(chip.modelData.name)
                                                 .arg(DownloadFormat.formatBytes(chip.modelData.size))
                            color: Theme.c.proceduralEditorPanel.bannerForeground
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSizeXs
                        }
                        IconButton {
                            anchors.verticalCenter: parent.verticalCenter
                            glyph: Theme.icons.trash
                            buttonSize: Theme.controlHeightSm
                            enabled: root.editable
                            tooltip: qsTr("Remove from the package")
                            onClicked: ProceduralEditor.removeAsset(chip.modelData.name)
                        }
                    }
                }
            }

            ThemedButton {
                text: qsTr("Import file")
                glyph: Theme.icons.upload
                enabled: root.editable
                tooltip: qsTr("Copy an image or .glb model into the package")
                onClicked: root.importFile()
                SearchAnchor {
                    searchId: "procedural-import"
                    title: qsTr("Import file into 3D scene package")
                    keywords: "asset image texture model glb png jpg webp procedural"
                }
            }
        }
    }

    Item {
        id: body
        visible: root.hasPackage
        anchors.top: tabs.bottom
        anchors.bottom: status.top
        width: parent.width

        FontMetrics {
            id: metrics
            font: editor.font
        }

        readonly property real lineHeight: editor.lineCount > 0 ? Math.max(1, editor.contentHeight / editor.lineCount)
                                                                 : metrics.height

        Rectangle {
            id: gutterBox
            width: Math.max(String(editor.lineCount).length, 2) * metrics.averageCharacterWidth + Theme.spacingLg * 2
            height: parent.height
            color: Theme.c.proceduralEditorPanel.gutterBackground
            clip: true

            ListView {
                id: gutter
                anchors.fill: parent
                interactive: false
                model: editor.lineCount
                delegate: Text {
                    required property int index
                    width: gutter.width
                    height: body.lineHeight
                    rightPadding: Theme.spacingLg
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignVCenter
                    text: index + 1
                    color: Theme.c.proceduralEditorPanel.gutterForeground
                    font: editor.font
                }
            }

            Binding {
                target: gutter
                property: "contentY"
                value: flick.contentY - editor.topPadding
            }
        }

        Flickable {
            id: flick
            anchors.left: gutterBox.right
            anchors.right: parent.right
            height: parent.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: AppScrollBar { }
            ScrollBar.horizontal: AppScrollBar { }

            TextArea.flickable: TextArea {
                id: editor
                readOnly: !root.editable || root.fromGraph
                wrapMode: TextArea.NoWrap
                color: Theme.c.proceduralEditorPanel.foreground
                selectionColor: Theme.c.proceduralEditorPanel.selection
                selectedTextColor: Theme.c.proceduralEditorPanel.selectionForeground
                font.family: Theme.monoFontFamily
                font.pixelSize: Theme.fontSizeSm
                selectByMouse: true
                persistentSelection: true
                background: Rectangle {
                    color: Theme.c.proceduralEditorPanel.background
                }
                onTextChanged: {
                    if (!root.loading)
                        ProceduralEditor.setText(root.currentFile, editor.text)
                }
                Keys.onPressed: (event) => {
                    if (event.key === Qt.Key_S && (event.modifiers & Qt.ControlModifier)) {
                        root.applyEdits()
                        event.accepted = true
                    }
                }
            }
        }

        ProceduralHighlighter {
            textDocument: editor.textDocument
            language: ProceduralEditor.languageFor(root.currentFile)
            keywordColor: Theme.c.proceduralEditorPanel.syntaxKeyword
            typeColor: Theme.c.proceduralEditorPanel.syntaxType
            builtinColor: Theme.c.proceduralEditorPanel.syntaxBuiltin
            stringColor: Theme.c.proceduralEditorPanel.syntaxString
            commentColor: Theme.c.proceduralEditorPanel.syntaxComment
            numberColor: Theme.c.proceduralEditorPanel.syntaxNumber
        }
    }

    Rectangle {
        id: status
        visible: root.hasPackage
        anchors.bottom: parent.bottom
        width: parent.width
        height: Theme.controlHeightSm + Theme.spacingXs
        color: Theme.c.proceduralEditorPanel.bannerBackground

        Text {
            anchors.left: parent.left
            anchors.leftMargin: Theme.spacingMd
            anchors.right: parent.right
            anchors.rightMargin: Theme.spacingMd
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: ProceduralEditor.readOnly ? qsTr("%1 is read-only").arg(ProceduralEditor.packageId)
                  : root.fromGraph ? qsTr("%1 - main.lua is made by the scene graph").arg(ProceduralEditor.packageId)
                  : ProceduralEditor.dirty ? qsTr("%1 - unapplied edits").arg(ProceduralEditor.packageId)
                                           : ProceduralEditor.packageId
            color: Theme.c.proceduralEditorPanel.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }
    }

    EmptyState {
        anchors.centerIn: parent
        width: Math.min(parent.width - Theme.spacing3xl, 300)
        visible: !root.hasPackage
        compact: true
        title: qsTr("No package open")
        hint: qsTr("Select a 3D scene, pick a package above, or create a new one.")
    }
}
