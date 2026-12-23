import QtQuick
import Drift

// A light over a model that ignores scene lights, so the notice shows as well.
Item {
    id: root

    implicitWidth: 420
    implicitHeight: 900

    property bool previewReady: false

    PreviewMockData {
        id: mock
        model3d: true
    }

    Connections {
        target: mock
        function onReadyChanged() {
            EditorState.setClipSceneLighting(EditorState.selectedTrack, EditorState.selectedClip, "off")
            EditorState.addLight()
            root.previewReady = true
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inspector.height
        clip: true

        LightInspector {
            id: inspector
            width: parent.width
        }
    }
}
