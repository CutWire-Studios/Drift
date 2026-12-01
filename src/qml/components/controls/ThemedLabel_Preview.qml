import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingSm

    ThemedLabel { text: "Muted extra small" }
    ThemedLabel { text: "Muted small"; size: "sm" }
    ThemedLabel { text: "Muted base"; size: "base" }
    ThemedLabel { text: "Default extra small"; tone: "default" }
    ThemedLabel { text: "Default small"; tone: "default"; size: "sm" }
    ThemedLabel { text: "Default base"; tone: "default"; size: "base" }
}
