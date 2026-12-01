import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 320

    Item {
        id: mockPool

        function panel(type) {
            return type === "assets" ? assets : type === "properties" ? properties : preview
        }

        function label(type) {
            return type === "assets" ? "Assets" : type === "properties" ? "Properties" : "Preview"
        }

        WorkspacePlaceholderPanel { id: assets; label: "Assets" }
        WorkspacePlaceholderPanel { id: properties; label: "Properties" }
        WorkspacePlaceholderPanel { id: preview; label: "Preview" }
    }

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingXl

        Item {
            width: 340
            height: parent.height

            WorkspaceSlot {
                node: ({ panels: [{ type: "preview" }] })
                pool: mockPool
            }
        }

        Item {
            width: 340
            height: parent.height

            WorkspaceSlot {
                node: ({ panels: [{ type: "assets" }, { type: "properties" }], active: 1 })
                pool: mockPool
            }
        }
    }
}
