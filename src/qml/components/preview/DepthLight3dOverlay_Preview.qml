import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    // The editor view (stream 1) draws nothing until the 3D viewport is open. The light grips need
    // the clip's depth map, which is an estimated sidecar, so they only appear once depth is installed and run.
    onPreviewReadyChanged: if (previewReady) {
        EditorState.addEffect(EditorState.selectedTrack, EditorState.selectedClip, "depth.relight")
        EditorState.preview.viewport3dOpen = true
    }

    PreviewViewport {
        id: vp
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        stream: 1
        toolHost.forcedTool: "transform"
        toolHost.tools: ({ transform: tool })
    }

    Component {
        id: tool
        DepthLight3dOverlay {
            x: vp.canvas.x
            y: vp.canvas.y
            width: vp.canvas.width
            height: vp.canvas.height
        }
    }
}
