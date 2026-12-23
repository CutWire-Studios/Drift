import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 320
    implicitHeight: 80

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        sceneGraph: true
    }

    Component.onCompleted: SceneGraph.watch(root)

    Loader {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        active: mock.ready

        sourceComponent: SceneOptionRow {
            controller: SceneGraph
            nodeId: "out"
            option: SceneGraph.nodeInfo("out").options[0]
        }
    }
}
