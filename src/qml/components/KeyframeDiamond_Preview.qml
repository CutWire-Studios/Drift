import QtQuick
import Drift

Row {
    padding: Theme.spacingLg
    spacing: Theme.spacingLg

    // The diamond is 12 px in the inspector; scaled up so each state is readable.
    Repeater {
        model: [
            { label: "none", animated: false, enabled: true, curve: "" },
            { label: "parked", animated: true, enabled: false, curve: "" },
            { label: "animating", animated: true, enabled: true, curve: "" },
            { label: "scale curve", animated: true, enabled: true, curve: "scale" }
        ]

        Column {
            id: cell

            required property var modelData

            spacing: Theme.spacingMd

            Item {
                width: 72
                height: 72
                anchors.horizontalCenter: parent.horizontalCenter

                KeyframeDiamond {
                    anchors.centerIn: parent
                    scale: 5
                    animated: cell.modelData.animated
                    keysEnabled: cell.modelData.enabled
                    accentColor: cell.modelData.curve.length > 0
                                 ? Theme.keyframeCurveColor(cell.modelData.curve)
                                 : Theme.c.keyframeDiamond.accent
                }
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: cell.modelData.label
                color: Theme.c.themedTextField.foreground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }
        }
    }
}
