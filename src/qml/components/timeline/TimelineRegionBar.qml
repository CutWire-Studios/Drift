import QtQuick
import QtQuick.Controls.Basic
import Drift

// The ruler keeps the scrub gesture every other editor puts there: press or drag seeks. Alt-drag
// draws a new work area instead, so neither gesture has to give up the full width of the ruler.
// The highlighted bar in the bookmark lane moves the existing region, and its triangular ends
// resize it. Keeping those in separate vertical lanes avoids an old range invisibly capturing a
// redraw that starts inside it.
MouseArea {
    id: regionBar
    property var panel
    property bool playheadDragging: false
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    height: Theme.timelineRulerHeight
    z: 1
    enabled: !playheadDragging
    hoverEnabled: true
    preventStealing: true
    acceptedButtons: Qt.LeftButton | Qt.RightButton

    readonly property real minSeconds: 0.04
    property bool leftPress: false
    // Latched in onPressed: a modifier released mid-drag must not switch gesture halfway.
    property bool drawingRegion: false
    property real pressX: 0
    property real pointerSceneX: 0
    property real anchorSeconds: 0
    property bool moved: false
    // Ctrl (Cmd) held: scrub without snapping. Read on every move, not latched.
    property bool noSnap: false

    function secondsAt(x) { return Math.max(0, x / panel.pxPerSecond) }
    function snapped(seconds) { return Math.max(0, EditorState.snapTime(seconds)) }

    function scrubTo(x) {
        const raw = secondsAt(x)
        // snapPlayheadTime leaves the playhead out of its own target list, so a scrub near where
        // it already sits does not snap to itself.
        const t = noSnap ? raw : Math.max(0, EditorState.snapPlayheadTime(raw))
        panel.snapGuideSeconds = EditorState.snapEnabled && !noSnap && Math.abs(t - raw) > 0.0005 ? t : -1
        EditorState.playheadSeconds = t
    }

    function updateRegion(x) {
        if (!moved && Math.abs(x - pressX) < Application.styleHints.startDragDistance)
            return
        moved = true
        const t = snapped(secondsAt(x))
        panel.workAreaDragIn = Math.min(anchorSeconds, t)
        panel.workAreaDragOut = Math.max(anchorSeconds, t)
        panel.workAreaDragging = true
    }

    function trackPointer(x) {
        if (drawingRegion)
            updateRegion(x)
        else
            scrubTo(x)
    }

    cursorShape: Qt.PointingHandCursor

    // Edge autoscroll while held near the pane edge, so neither gesture is limited to what is on
    // screen. sceneX is kept so the timer can re-resolve the pointer after the view moves.
    Timer {
        interval: 16
        repeat: true
        running: regionBar.leftPress && (!regionBar.drawingRegion || regionBar.moved)
                 && typeof panel.dragEdgeScroll === "function"
        onTriggered: {
            const localX = regionBar.mapFromItem(null, regionBar.pointerSceneX, 0).x
            const viewportX = localX - panel.timelineViewX
            const edgeX = Math.min(48, panel.timelineViewW * 0.25)
            let dx = 0
            if (viewportX < edgeX)
                dx = -Math.min(24, 6 + (edgeX - viewportX) * 0.4)
            else if (viewportX > panel.timelineViewW - edgeX)
                dx = Math.min(24, 6 + (viewportX - (panel.timelineViewW - edgeX)) * 0.4)
            if (dx !== 0 && panel.dragEdgeScroll(dx, 0).x !== 0)
                regionBar.trackPointer(regionBar.mapFromItem(null, regionBar.pointerSceneX, 0).x)
        }
    }

    onPressed: (mouse) => {
        if (mouse.button === Qt.RightButton) {
            regionMenu.popup()
            return
        }
        panel.forceActiveFocus()
        leftPress = true
        drawingRegion = (mouse.modifiers & Qt.AltModifier) !== 0
        noSnap = Manip.fromQtFlags(mouse.modifiers).noSnap
        pressX = mouse.x
        pointerSceneX = mapToItem(null, mouse.x, 0).x
        moved = false
        if (drawingRegion) {
            anchorSeconds = snapped(secondsAt(mouse.x))
        } else {
            // Seeking is not a selection change: scrubbing to look at a different point used to
            // drop the clip you were editing.
            panel.beginPlayheadSeek()
            scrubTo(mouse.x)
        }
    }
    onPositionChanged: (mouse) => {
        if (!leftPress)
            return
        pointerSceneX = mapToItem(null, mouse.x, 0).x
        noSnap = Manip.fromQtFlags(mouse.modifiers).noSnap
        trackPointer(mouse.x)
    }
    onReleased: (mouse) => {
        if (mouse.button === Qt.LeftButton) {
            if (drawingRegion) {
                if (moved && panel.workAreaDragOut - panel.workAreaDragIn >= minSeconds) {
                    EditorState.setWorkArea(panel.workAreaDragIn, panel.workAreaDragOut)
                    panel.beginPlayheadSeek()
                    EditorState.playheadSeconds = panel.workAreaDragIn
                    panel.endPlayheadSeek()
                }
            } else {
                panel.endPlayheadSeek()
            }
        }
        panel.workAreaDragging = false
        panel.snapGuideSeconds = -1
        leftPress = false
        drawingRegion = false
        moved = false
    }
    onCanceled: {
        if (leftPress && !drawingRegion)
            panel.endPlayheadSeek()
        panel.workAreaDragging = false
        panel.snapGuideSeconds = -1
        leftPress = false
        drawingRegion = false
        moved = false
    }
    // MouseArea would otherwise swallow wheel and block Ctrl-zoom.
    onWheel: (wheel) => panel.handleTimelineWheel(wheel)

    ThemedToolTip {
        text: qsTr("Click or drag to seek, Alt-drag to set the work area")
        visible: regionBar.containsMouse && !regionBar.pressed && !regionBar.playheadDragging
    }
    TimelineRegionContextMenu { id: regionMenu }
}
