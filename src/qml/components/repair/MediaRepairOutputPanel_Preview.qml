import QtQuick
import Drift

// The save options for the preview clip, or the last of --repair-media=<a.mp4,b.mp4>; beside it
// the phone variant, which has no output paths to choose.
Item {
    id: root
    implicitWidth: 760
    implicitHeight: 640

    property bool started: false
    readonly property bool previewReady: root.started && !EditorState.mediaRepair.scanning

    Component.onCompleted: {
        const arg = Qt.application.arguments.find(a => a.startsWith("--repair-media="))
        const files = arg ? arg.substring(15).split(",") : [PreviewMediaDir + "/sunset-waves.mp4"]
        for (const file of files)
            EditorState.mediaRepair.openPath(file)
        root.started = true
    }

    Row {
        anchors.fill: parent
        spacing: Theme.spacingMd

        MediaRepairOutputPanel {
            width: (parent.width - parent.spacing) / 2
            height: parent.height
            shown: true
        }
        MediaRepairOutputPanel {
            width: (parent.width - parent.spacing) / 2
            height: parent.height
            shown: true
            compact: true
        }
    }
}
