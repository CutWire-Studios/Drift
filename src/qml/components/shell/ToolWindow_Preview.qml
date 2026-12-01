import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 300

    readonly property var toolWindow: window

    ToolWindow {
        id: window
        title: "Example tool"
        width: 480
        height: 300

        EmptyState {
            anchors.centerIn: parent
            glyph: Theme.icons.layers
            title: "Tool content"
            hint: "ToolWindow hosts this in a window on desktop and a full-screen sheet on Android."
            actionText: "Close"
            onActionTriggered: window.close()
        }
    }
}
