import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    // 3D sound on, so the section, the disabled pan and the project group show.
    Connections {
        target: mock
        function onReadyChanged() {
            if (!mock.ready)
                return
            EditorState.setClipSpatialEnabled(EditorState.selectedTrack, EditorState.selectedClip, true)
            EditorState.setClipSpatialValue(EditorState.selectedTrack, EditorState.selectedClip, "direction", -35)
            EditorState.projectFile.setSpatialRoom("studio")
        }
    }

    AudioInspector {
        anchors.fill: parent
    }
}
