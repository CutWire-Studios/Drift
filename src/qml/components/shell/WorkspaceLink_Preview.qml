import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 120

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingLg

        WorkspaceLink {
            label: "Open in Color ↗"
            target: ({ workspace: "color" })
        }

        WorkspaceLink {
            target: ({ panel: "colorPanel" })
        }

        WorkspaceLink {
            label: "Inactive link"
            active: false
        }
    }
}
