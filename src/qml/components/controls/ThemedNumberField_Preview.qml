import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ThemedNumberField { width: 120; value: 42 }
    ThemedNumberField { width: 120; value: 0.5; from: 0; to: 1; step: 0.01; decimals: 2 }
    ThemedNumberField { width: 120; value: 90; from: 0; to: 360; unit: "deg" }
    ThemedNumberField { width: 120; value: 7; enabled: false }
}
