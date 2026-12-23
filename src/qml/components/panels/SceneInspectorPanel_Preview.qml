import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 640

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
        onReadyChanged: SceneGraph.select("ball", false)
    }

    SceneInspectorPanel {
        anchors.fill: parent
        shown: true
    }
}
