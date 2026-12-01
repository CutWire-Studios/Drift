import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 460
    implicitHeight: 220

    readonly property var toolWindow: tip

    RichToolTip {
        id: tip
        parent: Overlay.overlay
        x: 20
        y: 20
        visible: true
        timeout: -1
        title: "Split clip"
        body: "Cuts the selected clip at the playhead."
        shortcut: "Ctrl+B"
        state: "Enabled"
    }
}
