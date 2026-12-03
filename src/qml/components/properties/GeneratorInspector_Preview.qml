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
                EditorState.addGeneratorClip(EditorState.generatorCatalog()[0].id, 1, 1)
            }
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inspector.height
        clip: true

        GeneratorInspector {
            id: inspector
            width: parent.width
        }
    }
}
