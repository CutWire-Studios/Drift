import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    CollectMediaDialog {
        id: dlg
        folder: "file:///home/user/Projects/Holiday"
    }
}
