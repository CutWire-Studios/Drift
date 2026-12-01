import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ThemedCheckBox { text: "Unchecked" }
    ThemedCheckBox { text: "Checked"; checked: true }
    ThemedCheckBox { text: "Partially checked"; tristate: true; checkState: Qt.PartiallyChecked }
    ThemedCheckBox { text: "Disabled"; enabled: false }
    ThemedCheckBox { text: "Disabled checked"; enabled: false; checked: true }
}
