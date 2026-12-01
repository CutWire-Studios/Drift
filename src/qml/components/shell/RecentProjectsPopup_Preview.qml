import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 560

    readonly property var toolWindow: popup

    RecentProjectsPopup {
        id: popup
        x: Theme.spacingXl
        y: Theme.spacingXl
    }
}
