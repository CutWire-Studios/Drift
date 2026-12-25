import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 360
    implicitHeight: 640

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        sceneGraph: true
    }

    Component.onCompleted: SceneGraph.watch(root)

    SceneExposedList {
        anchors.fill: parent
        controller: SceneGraph
    }
}
