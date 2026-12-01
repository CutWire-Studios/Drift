import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    ReverseProgressDialog {
        id: dlg
        pendingSeconds: 84.5
    }
}
