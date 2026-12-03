import QtQuick
import Drift

Grid {
    padding: Theme.spacingMd
    columns: 4
    spacing: Theme.spacingMd

    ThemedButton { text: "Primary"; variant: "primary" }
    ThemedButton { text: "Secondary" }
    ThemedButton { text: "Ghost"; variant: "ghost" }
    ThemedButton { text: "Destructive"; variant: "destructive" }
    ThemedButton { text: "Primary"; variant: "primary"; enabled: false }
    ThemedButton { text: "Secondary"; enabled: false }
    ThemedButton { text: "Ghost"; variant: "ghost"; enabled: false }
    ThemedButton { text: "Destructive"; variant: "destructive"; enabled: false }
    ThemedButton { text: "With icon"; glyph: Theme.icons.plus; variant: "primary" }
    ThemedButton { text: "Download"; glyph: Theme.icons.download }
    ThemedButton { text: "Flat"; flat: true }
    ThemedButton { glyph: Theme.icons.trash; variant: "destructive" }
}
