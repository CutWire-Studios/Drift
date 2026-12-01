import QtQuick
import Drift

Column {
    implicitWidth: 280
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    FontPicker { width: parent.width - 2 * Theme.spacingMd }
    FontPicker { width: parent.width - 2 * Theme.spacingMd; family: "Inter" }
}
