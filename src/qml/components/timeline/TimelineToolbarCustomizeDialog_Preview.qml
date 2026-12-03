import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 720

    readonly property var toolWindow: dlg

    TimelineToolbarCustomizeDialog {
        id: dlg
        Component.onCompleted: dlg.open()
    }
}
