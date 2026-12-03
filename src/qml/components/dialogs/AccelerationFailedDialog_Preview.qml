import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    Component.onCompleted: Qt.callLater(() => dlg.openFor("cuda", "CUDA initialisation failed: driver version is insufficient for runtime version", true))

    AccelerationFailedDialog {
        id: dlg
    }
}
