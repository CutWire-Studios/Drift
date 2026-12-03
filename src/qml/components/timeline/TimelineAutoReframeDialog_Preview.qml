import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 480

    readonly property var toolWindow: dlg

    TimelineAutoReframeDialog {
        id: dlg
        Component.onCompleted: dlg.openFor(0, 0)
    }
}
