import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ThemedSlider { width: 240; value: 0; label: "Min" }
    ThemedSlider { width: 240; value: 0.4; label: "Mid" }
    ThemedSlider { width: 240; value: 1; label: "Max" }
    ThemedSlider { width: 240; value: 0.6; label: "Disabled"; enabled: false }
}
