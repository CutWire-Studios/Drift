import QtQuick
import Drift

Item {
    implicitWidth: 300
    implicitHeight: 160

    readonly property var toolWindow: menu

    ThemedContextMenu {
        id: menu
        x: Theme.spacingXl
        y: Theme.spacingXl
        implicitWidth: 248

        WorkspaceMenuItem {
            text: "Open in Color"
            icon.name: Theme.icons.sparkles
            target: ({ workspace: "color" })
        }

        WorkspaceMenuItem {
            text: "Open in Audio"
            icon.name: Theme.icons.audioLines
            target: ({ workspace: "audio" })
        }
    }
}
