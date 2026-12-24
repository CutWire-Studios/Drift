import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    // The camera is selected; its depth of field goes on with the focus short of the stage, so the
    // plane stands apart from the frame the frustum draws there.
    PreviewMockData {
        id: mock
        camera: true
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (!mock.ready)
                return
            EditorState.setCameraDepthOfField(EditorState.selectedTrack, EditorState.selectedClip, true)
            EditorState.setClipPropertyValue(EditorState.selectedTrack, EditorState.selectedClip, "focusDistance",
                                             EditorState.playheadSeconds, 1200)
        }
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
            CameraFocusOverlay {
                x: vp.canvas.x
                y: vp.canvas.y
                width: vp.canvas.width
                height: vp.canvas.height
            }
        }
    }
}
