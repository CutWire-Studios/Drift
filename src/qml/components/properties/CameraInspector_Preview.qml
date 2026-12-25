import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 1280

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready) {
                EditorState.addCameraClip(1, 4)
                // Both lens groups open, so their rows show.
                EditorState.setCameraDepthOfField(EditorState.selectedTrack, EditorState.selectedClip, true)
                EditorState.setCameraFog(EditorState.selectedTrack, EditorState.selectedClip, true)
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
