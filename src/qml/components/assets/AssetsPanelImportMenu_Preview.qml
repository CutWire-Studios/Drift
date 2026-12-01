import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 360

    readonly property var toolWindow: menu

    AssetsPanelImportMenu {
        id: menu
    }

    Component.onCompleted: menu.popup(Theme.spacingMd, Theme.spacingMd)
}
