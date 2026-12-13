import QtQuick
import Drift

// Grab area for the volume line that TimelineTrackItem draws over a clip's waveform. Only the few
// pixels around the line belong to it, so the rest of the clip still moves and selects. Dragging
// shifts the whole volume curve up or down; the maths lives in TimelineTrackItem and AppController.
MouseArea {
    id: line

    required property var owner

    // Set when Esc puts the volume back mid-drag: later moves are ignored until release.
    property bool reverted: false
    // The curve's gain under the press, which the drag is measured from.
    property real pressGain: 0

    anchors.fill: parent
    enabled: owner.timelineFadeHandles && owner.trackClips !== null
    hoverEnabled: true
    preventStealing: true
    acceptedButtons: Qt.LeftButton
    cursorShape: Qt.SizeVerCursor
    // The parameter type is what makes this contains(QPointF). Without it Qt ignores the mask
    // and the whole clip grabs the press.
    containmentMask: QtObject {
        function contains(point: point): bool {
            return line.owner.trackClips.volumeLineHit(line.owner.clipId, point.x, point.y)
        }
    }

    onPressed: (mouse) => {
        Qt.callLater(function() { owner.forceActiveFocus() })
        reverted = false
        pressGain = owner.trackClips.volumeLineGain(owner.clipId, mouse.x)
        EditorState.drag.begin("volume", DragSession.Mouse, qsTr("Adjust volume"))
    }

    onPositionChanged: (mouse) => {
        if (!pressed || reverted)
            return
        EditorState.previewOffsetClipVolume(owner.trackIndex, owner.clipIndex,
                                            owner.trackClips.volumeDragDeltaDb(owner.clipId, pressGain, mouse.y))
        EditorState.drag.update(owner.trackClips.volumeDragLabel(owner.clipId, mouse.y))
    }

    onReleased: {
        reverted = false
        EditorState.drag.commit()
    }

    onCanceled: EditorState.drag.cancel()

    Connections {
        target: EditorState.drag
        function onCancelled() {
            if (line.pressed)
                line.reverted = true
        }
    }
}
