import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 360

    AssetsPanelImportMenu {
        id: menu
    }

    Component.onCompleted: menu.popup(Theme.spacingMd, Theme.spacingMd)
}
