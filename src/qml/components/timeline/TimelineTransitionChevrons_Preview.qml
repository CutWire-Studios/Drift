import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 140

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        TimelineTransitionChevrons {
            width: 240
            height: 24
            color: Theme.c.timelinePlayheadLine.foreground
        }
        TimelineTransitionChevrons {
            width: 120
            height: 40
            color: Theme.c.timelinePlayheadLine.foreground
        }
    }
}
