import QtQuick
import Drift

// The list with the preview clip, or the files in --repair-media=<a.mp4,b.mp4>, once checked;
// beside it the phone variant (bin videos only).
Item {
    id: root
    implicitWidth: 760
    implicitHeight: 520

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

        MediaRepairFilesPanel {
            width: (parent.width - parent.spacing) / 2
            height: parent.height
            shown: true
        }
        MediaRepairFilesPanel {
            width: (parent.width - parent.spacing) / 2
            height: parent.height
            shown: true
            binOnly: true
        }
    }
}
