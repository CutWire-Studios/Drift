import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    ImageViewerDialog {
        id: dlg
        entry: ({ url: "qrc:/app/drift.png", imageWidth: 512, imageHeight: 512, tool: "capture_preview", args: "time=3.5" })
    }
}
