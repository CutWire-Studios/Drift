import QtQuick
import Drift

// The bare block map at three cell sizes over the preview clip (or the last of
// --repair-media=<a.mp4,b.mp4>), the middle one with a selection outlined.
Item {
    id: root
    implicitWidth: 720
    implicitHeight: 420

    property bool started: false
    readonly property bool previewReady: root.started && !EditorState.mediaRepair.scanning

    Component.onCompleted: {
        const arg = Qt.application.arguments.find(a => a.startsWith("--repair-media="))
        const files = arg ? arg.substring(15).split(",") : [PreviewMediaDir + "/sunset-waves.mp4"]
        for (const file of files)
            EditorState.mediaRepair.openPath(file)
        root.started = true
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.c.mediaRepair.mapBackground

        Row {
            anchors.fill: parent
            anchors.margins: Theme.spacingMd
            spacing: Theme.spacingLg

            BlockMapItem {
                width: 200
                height: parent.height
                controller: EditorState.mediaRepair
                recovered: EditorState.mediaRepair.showRecovered
                colors: Theme.c.mediaRepair
                cellSize: 4
                cellGap: 1
            }
            BlockMapItem {
                id: middle
                width: 240
                height: parent.height
                controller: EditorState.mediaRepair
                recovered: EditorState.mediaRepair.showRecovered
                colors: Theme.c.mediaRepair
                cellSize: 8
                selectionOffset: middle.offsetOfCell(Math.floor(middle.cellCount / 3))
                selectionSize: middle.bytesPerCell * 6
            }
            BlockMapItem {
                width: 220
                height: parent.height
                controller: EditorState.mediaRepair
                recovered: EditorState.mediaRepair.showRecovered
                colors: Theme.c.mediaRepair
                cellSize: 16
                cellGap: 2
            }
        }
    }
}
