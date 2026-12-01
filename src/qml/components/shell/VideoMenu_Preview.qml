import QtQuick
import Drift

Item {
    implicitWidth: 300
    implicitHeight: 200

    readonly property var toolWindow: menu

    VideoMenu {
        id: menu
        x: Theme.spacingXl
        y: Theme.spacingXl
    }
}
