import QtQuick
import Drift

Item {
    implicitWidth: 300
    implicitHeight: 280

    readonly property var toolWindow: menu

    AppSettingsMenu {
        id: menu
        x: Theme.spacingXl
        y: Theme.spacingXl
    }
}
