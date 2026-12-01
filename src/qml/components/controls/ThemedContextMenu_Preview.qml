import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 320

    readonly property var toolWindow: menu

    ThemedContextMenu {
        id: menu
        parent: Overlay.overlay
        x: 40
        y: 20

        ThemedMenuItem { text: "Cut"; shortcutId: "edit.cut" }
        ThemedMenuItem { text: "Copy"; shortcutId: "edit.copy" }
        ThemedMenuItem { text: "Paste"; enabled: false }
        ThemedMenuSeparator {}
        ThemedMenuItem { text: "Checked item"; checkable: true; checked: true }
        ThemedMenuItem { text: "Delete" }
    }

    Component.onCompleted: menu.open()
}
