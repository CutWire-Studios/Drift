import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 60

    Row {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        GuidesPopoverPercentField { fraction: 0 }
        GuidesPopoverPercentField { fraction: 0.333 }
        GuidesPopoverPercentField { fraction: 1 }
    }
}
