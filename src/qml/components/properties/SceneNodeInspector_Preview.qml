import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 360
    implicitHeight: 720

    // The sliders ease to their values after they are made.
    property bool previewReady: false
    Timer {
        interval: 600
        running: mock.ready
        onTriggered: parent.previewReady = true
    }

    PreviewMockData {
        id: mock
        sceneGraph: true
    }

    Component.onCompleted: SceneGraph.watch(root)

    SceneNodeInspector {
        anchors.fill: parent
        controller: SceneGraph
        nodeId: mock.ready ? "paint" : ""
    }
}
