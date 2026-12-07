import QtQuick
import Drift

// The bar itself draws nothing: it is the ruler's input lane. The fixture gives it a ruler-sized
// strip to sit on and shows the live drag state it writes, so click, drag and Alt-drag can each be
// exercised by hand.
Item {
    implicitWidth: 640
    implicitHeight: 160

    Rectangle {
        anchors.fill: parent
        color: Theme.c.panelFrame.background
    }

    Rectangle {
        id: strip
        width: parent.width
        height: Theme.timelineRulerHeight
        color: Theme.c.timelineSeekStripFill.background
        // The ruler is the same surface as the page, so outline it to show its bounds.
        border.color: Theme.c.panelFrame.border
        border.width: Theme.c.panelFrame.borderWidth

        TimelineRegionBar {
            panel: stubPanel
        }
    }

    // What the gesture wrote, since the bar has no visuals of its own.
    Column {
        anchors.top: strip.bottom
        anchors.topMargin: Theme.spacingMd
        anchors.left: parent.left
        anchors.leftMargin: Theme.spacingMd
        spacing: Theme.spacingXs

        Text {
            text: qsTr("playhead: %1 s").arg(EditorState.playheadSeconds.toFixed(2))
            color: Theme.c.themedLabel.foreground
            font.pixelSize: Theme.fontSizeSm
        }
        Text {
            text: stubPanel.workAreaDragging
                  ? qsTr("drawing: %1 - %2 s").arg(stubPanel.workAreaDragIn.toFixed(2))
                                              .arg(stubPanel.workAreaDragOut.toFixed(2))
                  : qsTr("drawing: idle (hold Alt and drag)")
            color: Theme.c.themedLabel.foreground
            font.pixelSize: Theme.fontSizeSm
        }
        Text {
            text: qsTr("work area: %1").arg(EditorState.workAreaActive
                      ? EditorState.workAreaInSeconds.toFixed(2) + " - "
                        + EditorState.workAreaOutSeconds.toFixed(2) + " s"
                      : qsTr("none"))
            color: Theme.c.themedLabel.foreground
            font.pixelSize: Theme.fontSizeSm
        }
    }

    QtObject {
        id: stubPanel
        property real pxPerSecond: 80
        property real workAreaDragIn: 0
        property real workAreaDragOut: 0
        property bool workAreaDragging: false
        property real snapGuideSeconds: -1
        property real timelineViewX: 0
        property real timelineViewW: 640
        function forceActiveFocus() {}
        function beginPlayheadSeek() {}
        function endPlayheadSeek() {}
        function handleTimelineWheel(wheel) {}
    }
}
