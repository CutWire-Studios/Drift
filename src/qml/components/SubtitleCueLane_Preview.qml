import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 120

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        subtitles: true

        // The lane only shows while the selected subtitle clip is being edited.
        onReadyChanged: if (ready) {
            EditorState.subtitleEditing = true
            EditorState.playheadSeconds = 2
        }
    }

    SubtitleCueLane {
        width: parent.width
        pxPerSecond: 60
        contentWidth: 960
    }
}
