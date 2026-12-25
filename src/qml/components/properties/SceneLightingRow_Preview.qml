import QtQuick
import Drift

// A new model clip, which takes the scene lights with ACES, here at a raised exposure.
Item {
    id: root

    implicitWidth: 320
    implicitHeight: 260

    property bool previewReady: false

    PreviewMockData {
        id: mock
        model3d: true
    }

    Connections {
        target: mock
        function onReadyChanged() {
            EditorState.setClipSceneExposure(EditorState.selectedTrack, EditorState.selectedClip, 2.5)
            root.previewReady = true
        }
    }

    SceneLightingRow {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingMd
    }
}
