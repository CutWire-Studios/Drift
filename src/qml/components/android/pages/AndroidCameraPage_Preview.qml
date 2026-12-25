import QtQuick
import Drift

// The phone's camera tab at the narrowest width a phone gives it, with both lens groups open.
Item {
    implicitWidth: 360
    implicitHeight: 1400

    readonly property bool previewReady: mock.ready

    Component.onCompleted: Theme.inputModeOverride = "touch"
    Component.onDestruction: Theme.inputModeOverride = ""

    PreviewMockData {
        id: mock
        camera: true
    }

    Connections {
        target: mock
        function onReadyChanged() {
            EditorState.setCameraDepthOfField(EditorState.selectedTrack, EditorState.selectedClip, true)
            EditorState.setCameraFog(EditorState.selectedTrack, EditorState.selectedClip, true)
        }
    }

    AndroidCameraPage {
        anchors.fill: parent
    }
}
