import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 240

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (!mock.ready)
                return
            EditorState.playheadSeconds = 2
            EditorState.markWorkAreaIn()
            EditorState.playheadSeconds = 6
            EditorState.markWorkAreaOut()
        }
    }

    Flickable {
        id: view
        anchors.fill: parent
        contentWidth: width
        contentHeight: height
        clip: true

        TimelineWorkAreaOverlay {
            panel: QtObject {
                property real pxPerSecond: 80
                property real totalTracksHeightCached: 160
                readonly property bool shownWorkAreaActive: EditorState.workAreaActive
                readonly property real shownWorkAreaIn: EditorState.workAreaInSeconds
                readonly property real shownWorkAreaOut: EditorState.workAreaOutSeconds
            }
            view: view
        }
    }
}
