import QtQuick
import Drift

// The phone page, opened on the preview clip (or the last of --repair-media=<a.mp4,b.mp4>) the way
// the import toast opens a file that has no bin row.
Item {
    id: root
    implicitWidth: 393
    implicitHeight: 800

    property bool started: false
    readonly property bool previewReady: root.started && !EditorState.mediaRepair.scanning
    readonly property var toolWindow: mediaRepairWindow

    Component.onCompleted: {
        const arg = Qt.application.arguments.find(a => a.startsWith("--repair-media="))
        const files = arg ? arg.substring(15).split(",") : [PreviewMediaDir + "/sunset-waves.mp4"]
        for (const file of files)
            mediaRepairWindow.openFor("", file)
        root.started = true
    }

    MediaRepairWindow {
        id: mediaRepairWindow
        width: root.implicitWidth
        height: root.implicitHeight
    }
}
