import QtQuick
import Drift

// The preview clip, or the last of --repair-media=<a.mp4,b.mp4>, checked, with a frame from its
// middle picked.
Item {
    id: root
    implicitWidth: 420
    implicitHeight: 620

    property bool started: false
    property bool picked: false
    readonly property bool previewReady: root.started && !EditorState.mediaRepair.scanning
                                         && (!root.picked || !EditorState.mediaRepair.previewBusy)

    Component.onCompleted: {
        const arg = Qt.application.arguments.find(a => a.startsWith("--repair-media="))
        const files = arg ? arg.substring(15).split(",") : [PreviewMediaDir + "/sunset-waves.mp4"]
        for (const file of files)
            EditorState.mediaRepair.openPath(file)
        root.started = true
    }

    Connections {
        target: EditorState.mediaRepair
        function onScanFinished(fileId, ok) {
            if (!ok || fileId !== EditorState.mediaRepair.currentFileId)
                return
            EditorState.mediaRepair.selectFrame(Math.floor(EditorState.mediaRepair.report.frameCount / 2), 640)
            root.picked = true
        }
    }

    MediaRepairInspectorPanel {
        anchors.fill: parent
        shown: true
    }
}
