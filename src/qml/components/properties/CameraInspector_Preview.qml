import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 720

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready) {
                EditorState.addCameraClip(1, 4)
            }
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inspector.height
        clip: true

        CameraInspector {
            id: inspector
            width: parent.width
        }
    }
}
