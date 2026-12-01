import QtQuick
import Drift

Row {
    implicitWidth: 320
    implicitHeight: 60
    spacing: Theme.spacingLg
    padding: Theme.spacingMd

    GuidesPopoverPercentField { fraction: 0 }
    GuidesPopoverPercentField { fraction: 0.333 }
    GuidesPopoverPercentField { fraction: 1 }
}
