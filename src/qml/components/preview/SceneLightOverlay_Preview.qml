import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        model3d: true
        light: true
    }

    // The editor view (stream 1) draws nothing until it is enabled and the 3D viewport is open.
    Component.onCompleted: {
        EditorState.playback.setStreamEnabled(1, true)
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
        Item {
            SceneLightOverlay {
                x: vp.canvas.x
                y: vp.canvas.y
                width: vp.canvas.width
                height: vp.canvas.height
            }
        }
    }
}
