import QtQuick
import Drift

Item {
    implicitWidth: 460
    implicitHeight: 260

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingLg

        MissingAddonsRow {
            modelData: ({ id: "fx.glitch", name: "Glitch pack", version: "1.2.0" })
            transfers: ({})
        }

        MissingAddonsRow {
            modelData: ({ id: "fx.film", name: "Film looks", version: "0.9.1" })
            transfers: ({ "fx.film": { fraction: 0.4, phase: "Downloading" } })
        }

        MissingAddonsRow {
            modelData: ({ id: "font.display", name: "Display fonts", version: "" })
            transfers: ({ "font.display": { fraction: 0, phase: "Preparing" } })
        }
    }
}
