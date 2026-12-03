import QtQuick
import Drift

Grid {
    padding: Theme.spacingMd
    columns: 3
    spacing: Theme.spacingMd

    ThemedChip { text: "Primary" }
    ThemedChip { text: "Selected"; selected: true }
    ThemedChip { text: "Disabled"; enabled: false }
    ThemedChip { text: "Secondary"; variant: "secondary" }
    ThemedChip { text: "Secondary"; variant: "secondary"; selected: true }
    ThemedChip { text: "Outline"; variant: "outline" }
    ThemedChip { text: "Outline"; variant: "outline"; selected: true }
    ThemedChip { text: "Glyph"; glyph: Theme.icons.sparkles }
    ThemedChip { text: "Glyph"; glyph: Theme.icons.sparkles; selected: true }
}
