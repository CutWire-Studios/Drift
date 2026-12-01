import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 260
    implicitHeight: 200

    readonly property var toolWindow: menu

    ThemedContextMenu {
        id: menu
        parent: Overlay.overlay
        x: 20
        y: 20

        ThemedMenuItem { text: "Above" }
        ThemedMenuSeparator {}
        ThemedMenuItem { text: "Below" }
    }

    Component.onCompleted: menu.open()
}
