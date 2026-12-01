import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    Component.onCompleted: Qt.callLater(dlg.openDialog)

    ProjectPropertiesDialog {
        id: dlg
    }
}
