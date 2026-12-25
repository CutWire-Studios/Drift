import QtQuick
import Drift

Item {
    id: root

    implicitWidth: 960
    implicitHeight: 640

    property bool trackersAdded: false
    readonly property bool previewReady: mock.ready && root.trackersAdded

    PreviewMockData {
        id: mock

        // Two trackers on the selected clip, the second one selected, as after placing them on the preview.
        onReadyChanged: if (ready) {
            EditorState.tracking.addPointTracker(EditorState.selectedTrack, EditorState.selectedClip, 0.35, 0.45)
            ShellBridge.selectedTrackerId = EditorState.tracking.addPlanarTracker(
                EditorState.selectedTrack, EditorState.selectedClip,
                [Qt.point(0.55, 0.3), Qt.point(0.85, 0.3), Qt.point(0.85, 0.6), Qt.point(0.55, 0.6)])
            root.trackersAdded = true
        }
    }

    TrackingPanel {
        anchors.fill: parent
        shown: true
    }
}
