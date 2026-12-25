import QtQuick
import Drift

// The report on the preview clip, or on the last of --repair-media=<a.mp4,b.mp4>.
Item {
    id: root
    implicitWidth: 420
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

    MediaRepairReportPanel {
        anchors.fill: parent
        shown: true
    }
}
