import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ThemedComboBox { width: 200; model: ["Normal", "Multiply", "Screen", "Overlay"] }
    ThemedComboBox { width: 200; model: ["Normal", "Multiply", "Screen", "Overlay"]; currentIndex: 2 }
    ThemedComboBox { width: 200; model: ["Normal", "Multiply"]; enabled: false }
}
