pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Drift

// The selected node of the scene graph, and the inputs the scene exposes to its clips.
PanelFrame {
    id: root
    SearchAnchor {
        searchId: "scene-inspector"
        title: qsTr("3D scene inspector")
        keywords: "3d scene node inspector exposed parameters preset material script keyframe"
    }

    property bool shown: true
    property string currentTab: "node"

    readonly property var tabs: [
        { "id": "node", "label": qsTr("Node") },
        { "id": "exposed", "label": qsTr("Exposed") }
    ]

    function applyRequest() {
        const r = ShellBridge.panelRequest
        if (r && r.panel === "sceneInspector" && r.tab)
            currentTab = r.tab
    }

    Component.onCompleted: {
        SceneGraph.watch(root)
        applyRequest()
    }

    Connections {
        target: ShellBridge
        function onPanelRequestChanged() { root.applyRequest() }
    }

    // Undo in here is the graph's, as on the canvas. A text field that is being typed in keeps its own.
    Keys.onShortcutOverride: (event) => {
        const action = ShellBridge.scopedAction("nodes", event)
        if (action === "nodes.undo" || action === "nodes.redo")
            event.accepted = true
    }
    Keys.onPressed: (event) => {
        switch (ShellBridge.scopedAction("nodes", event)) {
        case "nodes.undo":
            SceneGraph.undo()
            event.accepted = true
            break
        case "nodes.redo":
            SceneGraph.redo()
            event.accepted = true
            break
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Row {
            Layout.fillWidth: true
            Layout.margins: Theme.spacingMd
            spacing: Theme.spacingSm

            Repeater {
                model: root.tabs

                ThemedChip {
                    required property var modelData
                    text: modelData.label
                    selected: root.currentTab === modelData.id
                    variant: "outline"
                    onClicked: root.currentTab = modelData.id
                }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.currentTab === "exposed" ? 1 : 0

            SceneNodeInspector {
                controller: SceneGraph
                nodeId: SceneGraph.selection.length === 1 ? SceneGraph.selection[0] : ""
            }
            SceneExposedList {
                controller: SceneGraph
            }
        }
    }
}
