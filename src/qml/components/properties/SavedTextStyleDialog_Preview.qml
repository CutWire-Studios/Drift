import QtQuick
import Drift

Item {
    implicitWidth: 670
    implicitHeight: 535

    readonly property var toolWindow: dialog

    SavedTextStyleDialog {
        id: dialog
        saving: true
        Component.onCompleted: openFor({ label: "testToDelete\n\n" })
    }
}
