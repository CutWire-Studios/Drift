import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    onPreviewReadyChanged: if (previewReady) {
        EditorState.addTextClip("Hello world", -1)
        editor.start(EditorState.selectedTrack, EditorState.selectedClip, false)
    }

    PreviewViewport {
        id: vp
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
    }

    InlineTextEditor {
        id: editor
        canvas: vp.canvas
        z: 150
    }
}
