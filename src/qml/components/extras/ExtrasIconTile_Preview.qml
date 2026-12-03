import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 120

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingXl

        ExtrasIconTile {
            icon: "wand"
            label: "Effects"
        }

        ExtrasIconTile {
            icon: "mic"
            accent: "#3b82f6"
            label: "Speech"
        }

        ExtrasIconTile {
            label: "Fallback letter"
        }

        ExtrasIconTile {
            tileSize: 64
            icon: "sparkles"
            accent: "#e11d48"
            label: "Large"
        }
    }
}
