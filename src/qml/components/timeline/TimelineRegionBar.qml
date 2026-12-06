import QtQuick
import QtQuick.Controls.Basic
import Drift

// The ruler always draws a new region. The highlighted bar in the bookmark lane moves the
// existing region, and its triangular ends resize it. Keeping those gestures in separate
// vertical lanes avoids an old range invisibly capturing a redraw that starts inside it.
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
    property real pressX: 0
    property real pointerSceneX: 0
    property real anchorSeconds: 0
    property bool moved: false

    function secondsAt(x) { return Math.max(0, x / panel.pxPerSecond) }
    function snapped(seconds) { return Math.max(0, EditorState.snapTime(seconds)) }
    function updateRegion(x) {
        if (!moved && Math.abs(x - pressX) < Application.styleHints.startDragDistance)
            return
        moved = true
        const t = snapped(secondsAt(x))
        panel.workAreaDragIn = Math.min(anchorSeconds, t)
        panel.workAreaDragOut = Math.max(anchorSeconds, t)
        panel.workAreaDragging = true
    }

    cursorShape: Qt.PointingHandCursor

    Timer {
        interval: 16
        repeat: true
        running: regionBar.leftPress && regionBar.moved && typeof panel.dragEdgeScroll === "function"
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
                regionBar.updateRegion(regionBar.mapFromItem(null, regionBar.pointerSceneX, 0).x)
        }
    }

    onPressed: (mouse) => {
        if (mouse.button === Qt.RightButton) {
            regionMenu.popup()
            return
        }
        panel.forceActiveFocus()
        leftPress = true
        pressX = mouse.x
        pointerSceneX = mapToItem(null, mouse.x, 0).x
        moved = false
        anchorSeconds = snapped(secondsAt(mouse.x))
    }
    onPositionChanged: (mouse) => {
        if (!leftPress)
            return
        pointerSceneX = mapToItem(null, mouse.x, 0).x
        updateRegion(mouse.x)
    }
    onReleased: (mouse) => {
        if (mouse.button === Qt.LeftButton) {
            if (moved && panel.workAreaDragOut - panel.workAreaDragIn >= minSeconds) {
                EditorState.setWorkArea(panel.workAreaDragIn, panel.workAreaDragOut)
                panel.beginPlayheadSeek()
                EditorState.playheadSeconds = panel.workAreaDragIn
                panel.endPlayheadSeek()
            } else if (!moved && leftPress) {
                panel.beginPlayheadSeek()
                EditorState.playheadSeconds = snapped(secondsAt(mouse.x))
                panel.endPlayheadSeek()
            }
        }
        panel.workAreaDragging = false
        panel.snapGuideSeconds = -1
        leftPress = false
        moved = false
    }
    onCanceled: {
        panel.workAreaDragging = false
        panel.snapGuideSeconds = -1
        leftPress = false
        moved = false
    }
    onWheel: (wheel) => panel.handleTimelineWheel(wheel)

    ThemedToolTip {
        text: qsTr("Click to seek, drag on the ruler to draw a new work area")
        visible: regionBar.containsMouse && !regionBar.pressed && !regionBar.playheadDragging
    }
    TimelineRegionContextMenu { id: regionMenu }
}
