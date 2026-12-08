import QtQuick
import Drift

// The chip on a playhead stand-in: mid-timeline, and at 0 s where it must not hang off the left edge.
Item {
    implicitWidth: 480
    implicitHeight: 120

    Rectangle {
        anchors.fill: parent
        color: Theme.c.panelFrame.background
    }

    Repeater {
        model: [0, 240]

        delegate: Item {
            required property real modelData
            x: modelData
            y: Theme.spacingLg
            width: Theme.playheadLineWidth
            height: 80

            Rectangle {
                anchors.fill: parent
                color: Theme.c.timelinePlayheadLine.foreground
            }
            TimelinePlayheadTimecode { }
        }
    }
}
