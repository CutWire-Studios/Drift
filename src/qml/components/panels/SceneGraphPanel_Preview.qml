import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 560

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        sceneGraph: true
    }

    SceneGraphPanel {
        anchors.fill: parent
        shown: true
    }
}
