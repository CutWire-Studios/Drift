import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 320

    readonly property var toolWindow: dlg

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    QtObject {
        id: stubColumn
        property var tracks: EditorState.tracks
        property int pendingDeleteTrack: 0
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready)
                dlg.open()
        }
    }

    TrackHeaderDeleteDialog {
        id: dlg
        column: stubColumn
    }
}
