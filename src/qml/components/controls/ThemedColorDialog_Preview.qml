import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 560

    readonly property var toolWindow: dlg

    ThemedColorDialog {
        id: dlg
        parent: Overlay.overlay
        title: "Pick a colour"
        selectedColor: "#ff6a3d"
    }

    Component.onCompleted: dlg.open()
}
