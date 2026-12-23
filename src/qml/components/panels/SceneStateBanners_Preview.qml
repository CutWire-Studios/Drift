import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 420
    implicitHeight: 200

    readonly property bool previewReady: mock.ready && SceneGraph.confirmText.length > 0

    PreviewMockData {
        id: mock
        sceneGraph: true
        onReadyChanged: SceneGraph.askRestore()
    }

    SceneStateBanners {
        width: parent.width
    }

    Component.onCompleted: SceneGraph.watch(root)
}
