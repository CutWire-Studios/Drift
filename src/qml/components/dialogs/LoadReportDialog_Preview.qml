import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dialog

    LoadReportDialog {
        id: dialog
        report: ({
            lost: ["Masks on track Main (1 clip)"],
            repaired: ["Markers", "Text on track Titles (2 clips)"],
            newer: ["Effects on track Overlay (1 clip)"]
        })
        Component.onCompleted: open()
    }
}
