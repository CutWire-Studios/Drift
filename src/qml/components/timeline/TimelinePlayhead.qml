import QtQuick
import Drift

// Playhead line and scrubber head.
Item {
    id: playhead

    property var panel
    property Flickable view
    property var interpolator
    readonly property bool dragging: playheadDragArea.drag.active || playheadLineDrag.drag.active
    readonly property bool headDragging: playheadDragArea.drag.active
    property bool applyingLiveSnap: false
    // Ctrl (Cmd) held: follow the pointer exactly. Read on every move, so it can be pressed or
    // released mid-drag; MouseArea moves the target before it reports the move, so it takes
    // effect one move late.
    property bool noSnap: false
    y: 0
    // Above the seek strip (z: 2), otherwise the scrub area
    // covers the handle and swallows the press before drag starts.
    z: 3
    width: Theme.playheadLineWidth
    height: Theme.timelineRulerHeight + Theme.timelineBookmarkRowHeight
            + panel.totalTracksHeightCached

    Binding {
        target: playhead
        property: "x"
        value: interpolator.seconds * panel.pxPerSecond
        when: !playheadDragArea.drag.active && !playheadLineDrag.drag.active
    }

    // Follow either drag live so the preview scrubs with it.
    onXChanged: {
        if (!dragging || applyingLiveSnap)
            return
        const raw = playhead.x / panel.pxPerSecond
        const snapped = noSnap ? Math.max(0, raw) : EditorState.snapPlayheadTime(raw)
        const magnetized = Math.abs(snapped - raw) > 0.000001
        applyingLiveSnap = true
        if (magnetized)
            playhead.x = snapped * panel.pxPerSecond
        EditorState.playheadSeconds = snapped
        applyingLiveSnap = false
        panel.snapGuideSeconds = magnetized ? snapped : -1
    }

    function finishSeek() {
        const raw = playhead.x / panel.pxPerSecond
        EditorState.playheadSeconds = noSnap ? Math.max(0, raw) : EditorState.snapPlayheadTime(raw)
        panel.snapGuideSeconds = -1
        noSnap = false
    }

    TimelinePlayheadLine { }

    TimelinePlayheadHead { }

    TimelinePlayheadTimecode {
        y: Theme.timelineRulerHeight + Theme.timelineBookmarkRowHeight
        visible: playhead.panel.playheadSeeking
    }

    // One cursor owner for both grab areas. Separate owners could briefly replace each other when
    // magnetic snapping moved the playhead out from under the pointer, leaving an arrow until the
    // surviving owner changed state again.
    TimelineCursorRequest {
        kind: "playheadScrub"
        // Latch for the entire drag even when magnetic snapping moves the item away from the
        // physical pointer. Hover owns the same request before and after the grab.
        active: playhead.dragging || playheadDragArea.containsMouse
                || playheadLineDrag.containsMouse
    }

    // Wide grab across the seek strip head.
    MouseArea {
        id: playheadDragArea
        width: Theme.playheadSeekGrabWidth
        height: Theme.timelineRulerHeight + Theme.timelineBookmarkRowHeight
        x: -(width - Theme.playheadLineWidth) / 2
        y: 0
        preventStealing: true
        hoverEnabled: true
        drag.target: playhead
        drag.axis: Drag.XAxis
        drag.threshold: 0
        drag.minimumX: 0
        drag.maximumX: view.contentWidth - Theme.playheadLineWidth
        onPressed: (mouse) => {
            playhead.noSnap = Manip.fromQtFlags(mouse.modifiers).noSnap
            panel.beginPlayheadSeek()
        }
        onPositionChanged: (mouse) => playhead.noSnap = Manip.fromQtFlags(mouse.modifiers).noSnap
        onReleased: {
            playhead.finishSeek()
            panel.endPlayheadSeek()
        }
        onCanceled: {
            playhead.finishSeek()
            panel.endPlayheadSeek()
        }
    }

    // Narrow grab down the timeline line — stays thin so clip
    // clicks aren't stolen.
    MouseArea {
        id: playheadLineDrag
        width: 7
        height: parent.height - playheadDragArea.height
        x: -(width - Theme.playheadLineWidth) / 2
        y: playheadDragArea.height
        preventStealing: true
        hoverEnabled: true
        drag.target: playhead
        drag.axis: Drag.XAxis
        drag.threshold: 0
        drag.minimumX: 0
        drag.maximumX: view.contentWidth - Theme.playheadLineWidth
        onPressed: (mouse) => {
            playhead.noSnap = Manip.fromQtFlags(mouse.modifiers).noSnap
            panel.beginPlayheadSeek()
        }
        onPositionChanged: (mouse) => playhead.noSnap = Manip.fromQtFlags(mouse.modifiers).noSnap
        onReleased: {
            playhead.finishSeek()
            panel.endPlayheadSeek()
        }
        onCanceled: {
            playhead.finishSeek()
            panel.endPlayheadSeek()
        }
    }
}
