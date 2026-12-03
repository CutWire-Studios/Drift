import QtQuick
import Drift

Item {
    implicitWidth: 280
    implicitHeight: content.implicitHeight

    Column {
        id: content
        width: parent.width
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        FontPicker { width: parent.width - 2 * Theme.spacingMd }
        FontPicker { width: parent.width - 2 * Theme.spacingMd; family: "Inter" }
    }
}
