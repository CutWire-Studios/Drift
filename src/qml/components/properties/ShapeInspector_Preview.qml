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
                EditorState.addShapeClip("rectangle", 1)
            }
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inspector.height
        clip: true

        ShapeInspector {
            id: inspector
            width: parent.width
        }
    }
}
