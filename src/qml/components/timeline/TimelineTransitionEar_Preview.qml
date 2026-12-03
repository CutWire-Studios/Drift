import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    TimelineTransitionEar {
        height: 32
        shown: true
        color: Theme.c.panelFrame.background
        gripColor: Theme.c.timelinePlayheadLine.foreground
        outlineColor: Theme.c.timelinePlayheadLine.foreground
    }
    TimelineTransitionEar {
        height: 56
        shown: true
        color: Theme.c.panelFrame.background
        gripColor: Theme.c.timelinePlayheadLine.foreground
        outlineColor: Theme.c.timelinePlayheadLine.foreground
    }
}
