import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 720

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready) {
                EditorState.addTransition(0, 0, "crossfade", 1.0)
                EditorState.selectTransition(0, 0)
            }
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inspector.height
        clip: true

        TransitionInspector {
            id: inspector
            width: parent.width
        }
    }
}
