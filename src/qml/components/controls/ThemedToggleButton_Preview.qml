import QtQuick
import Drift

Grid {
    padding: Theme.spacingMd
    columns: 3
    spacing: Theme.spacingMd

    ThemedToggleButton { text: "Off" }
    ThemedToggleButton { text: "On"; checked: true }
    ThemedToggleButton { text: "Disabled"; enabled: false }
    ThemedToggleButton { glyph: Theme.icons.layers; text: "Layers" }
    ThemedToggleButton { glyph: Theme.icons.layers; text: "Layers"; checked: true }
    ThemedToggleButton { glyph: Theme.icons.layers }
}
