import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 720

    TimelineToolbarCustomizeDialog {
        id: dlg
        Component.onCompleted: dlg.open()
    }
}
