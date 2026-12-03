import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 140

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingXl

        QuickSetupCard {
            width: 140
            height: 90
            text: "Normal"

            Text {
                anchors.centerIn: parent
                text: "Normal"
                color: Theme.c.quickSetupCard.foreground
                font.family: Theme.fontFamily
            }
        }

        QuickSetupCard {
            width: 140
            height: 90
            selected: true
            text: "Selected"

            Text {
                anchors.centerIn: parent
                text: "Selected"
                color: Theme.c.quickSetupCard.foreground
                font.family: Theme.fontFamily
            }
        }

        QuickSetupCard {
            width: 140
            height: 90
            enabled: false
            text: "Disabled"

            Text {
                anchors.centerIn: parent
                text: "Disabled"
                color: Theme.c.quickSetupCard.foregroundMuted
                font.family: Theme.fontFamily
            }
        }
    }
}
