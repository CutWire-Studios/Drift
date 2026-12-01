import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ThemedTextField { width: 240; placeholderText: "Empty with placeholder" }
    ThemedTextField { width: 240; text: "Filled" }
    ThemedTextField { width: 240; text: "Invalid"; errorText: "This value is not allowed" }
    ThemedTextField { width: 240; text: "Disabled"; enabled: false }
}
