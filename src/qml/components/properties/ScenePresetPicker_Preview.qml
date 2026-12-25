import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 320
    implicitHeight: 200

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        sceneGraph: true
    }

    Component.onCompleted: SceneGraph.watch(root)

    ScenePresetPicker {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        presets: mock.ready ? SceneGraph.nodeInfo("paint").presets : []
        current: mock.ready ? SceneGraph.nodeInfo("paint").preset : ""
    }
}
