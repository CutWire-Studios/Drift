import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 260
    implicitHeight: 260

    readonly property var toolWindow: menu

    ThemedContextMenu {
        id: menu
        parent: Overlay.overlay
        x: 20
        y: 20

        ThemedMenuItem { text: "Section"; sectionHeader: true }
        ThemedMenuItem { text: "Plain item" }
        ThemedMenuItem { text: "With shortcut"; shortcutId: "edit.copy" }
        ThemedMenuItem { text: "Checked"; checkable: true; checked: true }
        ThemedMenuItem { text: "Disabled"; enabled: false }
    }

    Component.onCompleted: menu.open()
}
