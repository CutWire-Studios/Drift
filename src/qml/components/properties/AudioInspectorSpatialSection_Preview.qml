import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 900

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    // 3D sound on, a little off to the right and above, orbiting, with a room chosen so every row shows.
    Connections {
        target: mock
        function onReadyChanged() {
            if (!mock.ready)
                return
            EditorState.setClipSpatialEnabled(EditorState.selectedTrack, EditorState.selectedClip, true)
            EditorState.setClipSpatialValue(EditorState.selectedTrack, EditorState.selectedClip, "direction", 40)
            EditorState.setClipSpatialValue(EditorState.selectedTrack, EditorState.selectedClip, "height", 15)
            EditorState.setClipSpatialValue(EditorState.selectedTrack, EditorState.selectedClip, "distance", 3)
            EditorState.setClipSpatialOrbit(EditorState.selectedTrack, EditorState.selectedClip, true, 12, true)
            EditorState.projectFile.setSpatialRoom("hall")
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: section.height
        clip: true

        AudioInspectorSpatialSection {
            id: section
            width: parent.width
        }
    }
}
