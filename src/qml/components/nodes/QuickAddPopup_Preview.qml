import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 520

    readonly property var toolWindow: popup

    QuickAddPopup {
        id: popup
        controller: Forge
    }

    Component.onCompleted: popup.openAt(40, 40, Qt.point(0, 0), null)
}
