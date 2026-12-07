import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    ExportProgressDialog {
        id: dlg
        exportedFile: "file:///preview-export.mp4"
    }
}
