import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 300
    implicitHeight: 120

    readonly property var toolWindow: tip

    ThemedToolTip {
        id: tip
        parent: Overlay.overlay
        x: 40
        y: 20
        visible: true
        timeout: -1
        text: "A plain tooltip"
    }
}
