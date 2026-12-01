import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 360

    readonly property var toolWindow: menu.contextMenu
    readonly property bool previewReady: mock.ready && keyed

    property bool keyed: false

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (!mock.ready)
                return
            const track = EditorState.selectedTrack
            EditorState.keyframes.addKeysAt(track, 0, ["scaleX", "scaleY"], 1)
            menu.trackIndex = track
            menu.openFor(0, 1)
            keyed = true
        }
    }

    TimelineKeyframeMenu {
        id: menu
    }
}
