import QtQuick
import Drift

// Work area highlight in the bookmark lane (between In/Out markers).
Rectangle {
    property var panel

    visible: panel.shownWorkAreaActive
    y: Theme.timelineRulerHeight
    height: Theme.timelineBookmarkRowHeight
    x: panel.shownWorkAreaIn * panel.pxPerSecond
    width: Math.max(0, (panel.shownWorkAreaOut - panel.shownWorkAreaIn) * panel.pxPerSecond)
    color: Qt.alpha(Theme.c.timelineBookmarkLaneHighlight.background, Theme.c.timelineBookmarkLaneHighlight.backgroundOpacity)
    z: 1
}
