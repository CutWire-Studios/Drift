import QtQuick
import Drift

// The lowest of five directional lights over a model that ignores scene lights: this device has no
// shadow left for it, so the warning and the ignored-clips notice both show, with the shadow controls.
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
            for (let i = 0; i < 5; ++i)
                EditorState.addLight()
            // The first light added sits lowest, below every light with a shadow.
            EditorState.selectClip(4, 0)
            EditorState.setLightType(4, 0, "directional")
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
