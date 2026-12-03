import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 260

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingLg

        ScrollStrip {
            width: parent.width
            height: 36
            Row {
                spacing: Theme.spacingSm
                Repeater {
                    model: 12
                    ThemedChip {
                        required property int index
                        text: "Chip " + (index + 1)
                        selected: index === 2
                    }
                }
            }
        }

        ScrollStrip {
            width: 140
            height: 140
            vertical: true
            Column {
                spacing: Theme.spacingSm
                Repeater {
                    model: 12
                    ThemedChip {
                        required property int index
                        text: "Chip " + (index + 1)
                    }
                }
            }
        }
    }
}
