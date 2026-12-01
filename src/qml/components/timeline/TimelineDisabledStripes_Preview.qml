import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 200

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        Rectangle {
            width: parent.width
            height: 48
            color: Theme.c.panelFrame.background
            TimelineDisabledStripes {
                anchors.fill: parent
            }
        }
        Rectangle {
            width: parent.width
            height: 48
            color: Theme.c.panelFrame.background
            TimelineDisabledStripes {
                anchors.fill: parent
                spacing: 14
                stripeWidth: 6
            }
        }
        Rectangle {
            width: 120
            height: 48
            color: Theme.c.panelFrame.background
            TimelineDisabledStripes {
                anchors.fill: parent
                opacity: 0.6
            }
        }
    }
}
