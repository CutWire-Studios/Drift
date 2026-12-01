import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    ColorWheel { label: "Lift" }
    ColorWheel { label: "Gamma"; offset: Qt.point(0.4, -0.3); luma: 0.2; animated: true }
    ColorWheel { label: "Gain"; size: 100; offset: Qt.point(-0.5, 0.2) }
}
