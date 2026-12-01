import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 40

    Rectangle {
        anchors.fill: parent
        color: Theme.c.panelFrame.background
    }

    Repeater {
        model: 6

        TimelineRulerTick {
            stepSeconds: 1
            pxPerSecond: 80
            rulerHeight: 32
            formatTick: function (seconds) {
                return "00:00:0" + seconds
            }
        }
    }
}
