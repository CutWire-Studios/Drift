import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 480

    readonly property bool previewReady: mock.ready && prepared
    property bool prepared: false

    PreviewMockData {
        id: mock
        procedural: true
        // Only the package the mock authored itself gets the extra files, never a real one.
        onReadyChanged: {
            if (ProceduralEditor.packageId.length === 0 && EditorState.selectedClipData.kind === "procedural")
                ProceduralEditor.open(EditorState.selectedClipData.procedural.packageId)
            if (ProceduralEditor.packageId === "user.preview_orb") {
                ProceduralEditor.importAsset("file://" + PreviewMediaDir + "/../cube.glb")
                if (ProceduralEditor.addIncludeFile("common"))
                    panel.currentFile = "common.glsl"
            }
            prepared = true
        }
    }

    ProceduralEditorPanel {
        id: panel
        anchors.fill: parent
        shown: true
    }
}
