import QtQuick
import Drift

Item {
    implicitWidth: 280

    Column {
        anchors.fill: parent
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        FontPicker { width: parent.width - 2 * Theme.spacingMd }
        FontPicker { width: parent.width - 2 * Theme.spacingMd; family: "Inter" }
    }
}
