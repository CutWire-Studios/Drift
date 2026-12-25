import QtQuick
import Drift

// Checks the preview clip, or the files in --repair-media=<a.mp4,b.mp4> (the last one shown), and
// shows its block map once the check is done.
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

    MediaRepairMapPanel {
        anchors.fill: parent
        shown: true
    }
}
