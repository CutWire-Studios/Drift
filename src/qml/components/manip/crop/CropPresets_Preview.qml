import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 220

    Column {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        CropPresets {
            aspect: 0
            thirds: true
        }
        CropPresets {
            aspect: 16 / 9
            originalAspect: 4 / 3
            thirds: false
        }
        CropPresets {
            aspect: 4 / 3
            originalAspect: 4 / 3
            variant: "outline"
        }
        CropPresets {
            aspectChips: false
        }
    }
}
