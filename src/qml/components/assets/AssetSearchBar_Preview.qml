import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 220

    Column {
        anchors.fill: parent
        spacing: Theme.spacingMd

        AssetSearchBar {
            placeholderText: "Search effects"
        }
        AssetSearchBar {
            placeholderText: "Search effects"
            text: "glow"

            IconButton {
                glyph: Theme.icons.download
                variant: "ghost"
                buttonSize: Theme.controlHeight
            }
            IconButton {
                glyph: Theme.icons.sparkles
                variant: "ghost"
                buttonSize: Theme.controlHeight
            }
        }
        AssetSearchBar {
            placeholderText: "Search sounds"
            historyKey: "preview"
            history: ["whoosh", "rain", "applause"]
            tabs: [{ id: "a", label: "Effects" }, { id: "b", label: "Presets" }]
            currentTabId: "a"
        }
    }
}
