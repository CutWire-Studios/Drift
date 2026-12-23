import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 320
    implicitHeight: 700

    property string node: ""
    readonly property bool previewReady: node.length > 0

    PreviewMockData {
        id: mock
        sceneGraph: true
        // The text node has a control of most kinds.
        onReadyChanged: root.node = SceneGraph.addNode("text", Qt.point(0, 400))
    }

    Component.onCompleted: SceneGraph.watch(root)

    Column {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        spacing: Theme.spacingMd

        Repeater {
            model: root.node.length > 0 ? SceneGraph.nodeInfo(root.node).options : []

            SceneOptionRow {
                required property sceneOptionView modelData
                width: parent.width
                controller: SceneGraph
                nodeId: root.node
                option: modelData
            }
        }
    }
}
