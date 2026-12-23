import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 360
    implicitHeight: 520

    property string node: ""
    readonly property bool previewReady: node.length > 0

    PreviewMockData {
        id: mock
        sceneGraph: true
        onReadyChanged: {
            const id = SceneGraph.addNode("script", Qt.point(0, 400))
            SceneGraph.addScriptSocket(id, false)
            SceneGraph.addScriptSocket(id, true)
            SceneGraph.setCode(id, "-- a ring\nreturn { out = mesh.torus(100, 20) }")
            root.node = id
        }
    }

    Component.onCompleted: SceneGraph.watch(root)

    Loader {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        active: root.node.length > 0

        sourceComponent: SceneScriptEditor {
            controller: SceneGraph
            nodeId: root.node
            info: {
                Reactive.dependsOn(SceneGraph.revision)
                return SceneGraph.nodeInfo(root.node)
            }
        }
    }
}
