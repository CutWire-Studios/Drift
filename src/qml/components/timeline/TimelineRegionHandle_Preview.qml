import QtQuick
import Drift

// Both ends of the work area, at the ordinary bookmark row height and at a compact one, so the
// triangular cap and the full-height stem stay legible in either direction.
Item {
    implicitWidth: 360
    implicitHeight: 160

    Rectangle {
        anchors.fill: parent
        color: Theme.c.panelFrame.background
    }

    QtObject {
        id: stubPanel
        property real pxPerSecond: 80
        property real workAreaDragIn: 1
        property real workAreaDragOut: 4
        property bool workAreaDragging: false
        property real snapGuideSeconds: -1
    }

    Column {
        anchors.centerIn: parent
        spacing: Theme.spacingXl

        Row {
            spacing: Theme.spacingXl

            Rectangle {
                width: 60
                height: Theme.timelineBookmarkRowHeight
                color: Theme.c.timelineSeekStripFill.background
                // The strip is the same surface as the page, so outline it to show its bounds.
                border.color: Theme.c.panelFrame.border
                border.width: Theme.c.panelFrame.borderWidth
                TimelineRegionHandle {
                    panel: stubPanel
                    leansRight: true
                    height: parent.height
                }
            }
            Rectangle {
                width: 60
                height: Theme.timelineBookmarkRowHeight
                color: Theme.c.timelineSeekStripFill.background
                // The strip is the same surface as the page, so outline it to show its bounds.
                border.color: Theme.c.panelFrame.border
                border.width: Theme.c.panelFrame.borderWidth
                TimelineRegionHandle {
                    panel: stubPanel
                    leansRight: false
                    height: parent.height
                    x: parent.width - width
                }
            }
        }

        Row {
            spacing: Theme.spacingXl

            Rectangle {
                width: 60
                height: 10
                color: Theme.c.timelineSeekStripFill.background
                // The strip is the same surface as the page, so outline it to show its bounds.
                border.color: Theme.c.panelFrame.border
                border.width: Theme.c.panelFrame.borderWidth
                TimelineRegionHandle {
                    panel: stubPanel
                    leansRight: true
                    height: parent.height
                }
            }
            Rectangle {
                width: 60
                height: 10
                color: Theme.c.timelineSeekStripFill.background
                // The strip is the same surface as the page, so outline it to show its bounds.
                border.color: Theme.c.panelFrame.border
                border.width: Theme.c.panelFrame.borderWidth
                TimelineRegionHandle {
                    panel: stubPanel
                    leansRight: false
                    height: parent.height
                    x: parent.width - width
                }
            }
        }
    }
}
