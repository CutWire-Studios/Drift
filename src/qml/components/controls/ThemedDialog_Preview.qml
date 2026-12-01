import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 360

    readonly property var toolWindow: dlg

    ThemedDialog {
        id: dlg
        parent: Overlay.overlay
        title: "Dialog title"
        acceptText: "Apply"
        extraButtons: [{ "id": "extra", "text": "Extra" }]

        ThemedLabel {
            text: "Dialog body text goes here."
            tone: "default"
            size: "sm"
        }
    }

    Component.onCompleted: dlg.open()
}
