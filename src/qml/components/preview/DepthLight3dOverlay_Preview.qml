import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    onPreviewReadyChanged: if (previewReady)
        EditorState.addEffect(EditorState.selectedTrack, EditorState.selectedClip, "depth.relight")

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
