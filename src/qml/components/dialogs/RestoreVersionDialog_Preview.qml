import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dialog

    RestoreVersionDialog {
        id: dialog
        backups: [
            { id: "c", savedAt: new Date(2026, 4, 1, 10, 15), size: 48213 },
            { id: "b", savedAt: new Date(2026, 4, 1, 9, 2), size: 47002 },
            { id: "a", savedAt: new Date(2026, 3, 28, 18, 40), size: 1310720 }
        ]
        Component.onCompleted: open()
    }
}
