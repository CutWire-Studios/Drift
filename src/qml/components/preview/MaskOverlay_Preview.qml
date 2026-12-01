import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    onPreviewReadyChanged: if (previewReady)
        EditorState.addMaskToClip(EditorState.selectedTrack, EditorState.selectedClip, "ellipse")

    PreviewViewport {
        id: vp
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        toolHost.forcedTool: "mask"
        toolHost.tools: ({ mask: tool })
    }

    Component {
        id: tool
        MaskOverlay { }
    }
}
