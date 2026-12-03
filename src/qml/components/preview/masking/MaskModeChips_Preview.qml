import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 120

    Column {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        MaskModeChips { }
        MaskModeChips { touch: true }
    }
}
