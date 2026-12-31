import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 120

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    // A clip with 3D sound makes the row appear.
    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready)
                EditorState.setClipSpatialEnabled(EditorState.selectedTrack, EditorState.selectedClip, true)
        }
    }

    ExportDialogSpatialRow {
        x: Theme.spacingLg
        y: Theme.spacingLg
        width: parent.width - 2 * Theme.spacingLg
    }
}
