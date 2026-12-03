import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 540

    readonly property var toolWindow: popup

    GlobalSearchPopup {
        id: popup
        x: Theme.spacingXl
        y: Theme.spacingXl
        width: 480
        Component.onCompleted: search("crop")
    }
}
