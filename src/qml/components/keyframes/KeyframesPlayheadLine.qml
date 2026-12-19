import QtQuick
import Drift

Rectangle {
    required property var timeView

    readonly property real centerX: EditorState.playheadSeconds * timeView.pxPerSecond - timeView.contentX

    visible: centerX >= 0 && centerX <= parent.width
    x: centerX - width / 2
    width: Theme.playheadLineWidth
    height: parent.height
    color: Theme.c.timelinePlayheadLine.foreground
}
