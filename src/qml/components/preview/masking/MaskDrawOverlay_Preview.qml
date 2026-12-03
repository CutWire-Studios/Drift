import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    onPreviewReadyChanged: if (previewReady) {
        EditorState.addMaskToClip(EditorState.selectedTrack, EditorState.selectedClip, "rect")
        EditorState.preview.maskingTool = "rect"
    }

    PreviewViewport {
        id: vp
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        toolHost.forcedTool: "maskDraw"
        toolHost.tools: ({ maskDraw: tool })
    }

    Component {
        id: tool
        MaskDrawOverlay { }
    }
}
