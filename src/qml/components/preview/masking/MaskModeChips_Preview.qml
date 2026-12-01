import QtQuick
import Drift

Column {
    implicitWidth: 320
    implicitHeight: 120
    spacing: Theme.spacingLg
    padding: Theme.spacingMd

    MaskModeChips { }
    MaskModeChips { touch: true }
}
