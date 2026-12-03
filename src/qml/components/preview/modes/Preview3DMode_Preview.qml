import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock; model3d: true }

    // Stream 1 (the 3D view) renders nothing until it is enabled and the 3D viewport is open, as
    // Viewport3dPanel does when shown.
    Component.onCompleted: {
        EditorState.playback.setStreamEnabled(1, true)
        EditorState.preview.viewport3dOpen = true
    }

    PreviewViewport {
        id: vp
        anchors.fill: parent
        anchors.margins: Theme.spacingLg
        stream: 1

        Preview3DMode {
            anchors.fill: parent
            z: -1
            viewport: vp
        }
    }
}
