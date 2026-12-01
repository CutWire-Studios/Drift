import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 480

    TimelineAutoReframeDialog {
        id: dlg
        Component.onCompleted: dlg.openFor(0, 0)
    }
}
