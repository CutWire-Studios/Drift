import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 100

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingMd

        InterchangeStabilityChip {
            stability: "stable"
        }

        InterchangeStabilityChip {
            stability: "experimental"
        }
    }
}
