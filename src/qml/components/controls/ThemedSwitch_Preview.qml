import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ThemedSwitch { text: "Off" }
    ThemedSwitch { text: "On"; checked: true }
    ThemedSwitch { text: "Disabled"; enabled: false }
    ThemedSwitch { text: "Disabled on"; enabled: false; checked: true }
}
