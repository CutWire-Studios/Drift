import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    Component.onCompleted: Qt.callLater(() => dlg.openWith("Save text style", "Bold title"))

    NameDialog {
        id: dlg
        fieldLabel: "Style name"
    }
}
