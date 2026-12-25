pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Drift

// The 3D scene as a node graph: the generic node editor bound to the SceneGraph controller. Undo here
// is the scene's own history, never the project's.
PanelFrame {
    id: root
    SearchAnchor {
        searchId: "scene-graph"
        title: qsTr("3D scene graph")
        keywords: "3d scene nodes graph procedural sphere material light geometry no code"
    }

    property bool shown: true
    readonly property bool hasGraph: SceneGraph.sceneState === "graph"

    function openCode() {
        ShellBridge.goDeeper({ panel: "proceduralEditor" })
    }

    function addNode() {
        const at = Qt.point(editor.width / 2, editor.height / 3)
        editor.openQuickAdd(at, editor.canvas.toWorld(at.x, at.y), null)
    }

    function frameAll() {
        editor.canvas.userMoved = false
        editor.canvas.fitAll()
    }

    Component.onCompleted: {
        SceneGraph.watch(root)
        Qt.callLater(root.frameAll)
    }

    Connections {
        target: SceneGraph
        function onSceneOpened() { Qt.callLater(root.frameAll) }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            visible: root.hasGraph
            implicitHeight: toolbar.height + Theme.spacingSm * 2
            color: Theme.c.sceneGraphPanel.headerBackground

            Flow {
                id: toolbar
                x: Theme.spacingMd
                y: Theme.spacingSm
                width: parent.width - Theme.spacingMd * 2
                spacing: Theme.spacingSm

                Text {
                    height: Theme.controlHeight
                    width: Math.min(implicitWidth, toolbar.width)
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: SceneGraph.sceneName
                    color: Theme.c.sceneGraphPanel.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSm
                    font.weight: Font.Medium
                }
                Text {
                    visible: SceneGraph.clipCount > 1
                    height: Theme.controlHeight
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Used by %n clip(s)", "", SceneGraph.clipCount)
                    color: Theme.c.sceneGraphPanel.foregroundMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeXs
                }
                ThemedButton {
                    visible: SceneGraph.clipCount > 1
                    text: qsTr("Make a copy")
                    tooltip: qsTr("Give the selected clip its own copy of this scene")
                    onClicked: SceneGraph.makeCopy()
                }
                ThemedButton {
                    text: qsTr("Add")
                    glyph: Theme.icons.plus
                    enabled: SceneGraph.editable
                    tooltip: qsTr("Add a node")
                    onClicked: root.addNode()
                }
                IconButton {
                    glyph: Theme.icons.maximize
                    buttonSize: Theme.controlHeight
                    tooltip: qsTr("Fit the graph")
                    onClicked: root.frameAll()
                }
                IconButton {
                    glyph: Theme.icons.undo
                    buttonSize: Theme.controlHeight
                    tooltip: qsTr("Undo")
                    enabled: SceneGraph.canUndo
                    onClicked: SceneGraph.undo()
                }
                IconButton {
                    glyph: Theme.icons.redo
                    buttonSize: Theme.controlHeight
                    tooltip: qsTr("Redo")
                    enabled: SceneGraph.canRedo
                    onClicked: SceneGraph.redo()
                }
                ThemedButton {
                    text: qsTr("View code")
                    variant: "ghost"
                    tooltip: qsTr("Show the Lua this graph makes")
                    onClicked: root.openCode()
                }
            }
        }

        SceneStateBanners {
            Layout.fillWidth: true
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            NodeGraphEditor {
                id: editor
                anchors.fill: parent
                visible: root.hasGraph
                controller: SceneGraph
                onRequestInspector: ShellBridge.goDeeper({ panel: "sceneInspector", tab: "node" })
                onNodeDoubleClicked: ShellBridge.goDeeper({ panel: "sceneInspector", tab: "node" })
            }

            EmptyState {
                id: noScene
                anchors.centerIn: parent
                width: Math.min(parent.width - Theme.spacing3xl, 320)
                visible: SceneGraph.sceneState === "none"
                title: qsTr("Select a 3D scene clip")
                hint: qsTr("Or start a new one: build it from nodes, or change a ready-made scene.")
                actionText: qsTr("New scene")
                actionVariant: "primary"
                secondaryText: qsTr("New script")
                onActionTriggered: SceneGraph.newScene()
                onSecondaryTriggered: {
                    if (SceneGraph.newScript())
                        root.openCode()
                }
            }

            ThemedButton {
                anchors.horizontalCenter: parent.horizontalCenter
                y: noScene.y + noScene.height + Theme.spacingLg
                visible: noScene.visible && y + height <= parent.height
                variant: "ghost"
                text: qsTr("Browse templates")
                onClicked: ShellBridge.navigate("panel:assets.scenes3d")
            }

            EmptyState {
                anchors.centerIn: parent
                width: Math.min(parent.width - Theme.spacing3xl, 320)
                visible: !root.hasGraph && SceneGraph.sceneState !== "none"
                title: SceneGraph.sceneState === "script" ? qsTr("This scene is a script")
                                                          : qsTr("The graph is not open")
                actionText: qsTr("Open code")
                onActionTriggered: root.openCode()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            visible: root.hasGraph && SceneGraph.errorText.length > 0
            implicitHeight: errorRow.height + Theme.spacingSm * 2
            color: Theme.c.sceneGraphPanel.bannerBackground

            RowLayout {
                id: errorRow
                x: Theme.spacingMd
                y: Theme.spacingSm
                width: parent.width - Theme.spacingMd * 2
                spacing: Theme.spacingSm

                IconButton {
                    glyph: Theme.icons.warning
                    enabled: false
                    buttonSize: Theme.controlHeightSm
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    text: SceneGraph.behind ? qsTr("Showing the last working version. %1").arg(SceneGraph.errorText)
                                            : SceneGraph.errorText
                    color: Theme.c.sceneGraphPanel.error
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSm
                }
                ThemedButton {
                    visible: SceneGraph.errorNode.length > 0
                    text: qsTr("Show node")
                    onClicked: {
                        SceneGraph.select(SceneGraph.errorNode, false)
                        editor.canvas.frameSelection()
                    }
                }
            }
        }
    }
}
