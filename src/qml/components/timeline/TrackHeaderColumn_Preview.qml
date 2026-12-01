import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    TrackHeaderColumn {
        width: 240
        height: parent.height
        labelsWidth: 240
        tracks: EditorState.tracks
    }

    TrackHeaderColumn {
        x: 250
        width: 100
        height: parent.height
        labelsWidth: 100
        compact: true
        tracks: EditorState.tracks
    }
}
