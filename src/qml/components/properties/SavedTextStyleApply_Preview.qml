import QtQuick
import Drift

Item {
    implicitWidth: 670
    implicitHeight: 535

    readonly property var toolWindow: dialog

    SavedTextStyleDialog {
        id: dialog
        afterUpdate: true
        Component.onCompleted: openFor({ label: "testToDelete", matchingCount: 3, modifiedCount: 1 })
    }
}
