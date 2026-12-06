import QtQuick
import QtQuick.Controls.Basic
import Drift

Canvas {
    id: handle
    property var panel
    property bool leansRight: true
    property color fill: Theme.c.timelineWorkAreaEdge.foreground
    readonly property real minSeconds: 0.04
    property bool moved: false
    property real pressPointerX: 0
    property real pressIn: 0
    property real pressOut: 0
    readonly property bool cursorActive: resizeArea.containsMouse || resizeArea.pressed
    width: 12
    height: Theme.timelineBookmarkRowHeight
    onFillChanged: requestPaint()
    onLeansRightChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        ctx.fillStyle = fill
        const capHeight = Math.min(8, height)
        const stemWidth = 2

        // A Vegas-style triangular cap identifies which side owns the edge. The full-height
        // stem keeps the exact boundary visible at ordinary and compact timeline sizes.
        ctx.beginPath()
        if (leansRight) {
            ctx.moveTo(0, 0); ctx.lineTo(width, 0); ctx.lineTo(0, capHeight)
        } else {
            ctx.moveTo(width, 0); ctx.lineTo(0, 0); ctx.lineTo(width, capHeight)
        }
        ctx.closePath()
        ctx.fill()

        if (leansRight)
            ctx.fillRect(0, 0, stemWidth, height)
        else
            ctx.fillRect(width - stemWidth, 0, stemWidth, height)
    }

    MouseArea {
        id: resizeArea
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true

        function pointerXFor(mouse) {
            // Both the handle and this MouseArea move with the live preview. Converting through
            // scene coordinates feeds that movement back into the next sample. Adding the local
            // pointer to the handle's parent-space x gives the stable seek-strip coordinate.
            return handle.x + mouse.x
        }
        function secondsForPointerX(pointerX) {
            return Math.max(0, EditorState.snapTime(pointerX / handle.panel.pxPerSecond))
        }

        onPressed: (mouse) => {
            handle.pressPointerX = pointerXFor(mouse)
            handle.pressIn = EditorState.workAreaInSeconds
            handle.pressOut = EditorState.workAreaOutSeconds
            handle.moved = false
            handle.panel.workAreaDragIn = handle.pressIn
            handle.panel.workAreaDragOut = handle.pressOut
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            const pointerX = pointerXFor(mouse)
            if (!handle.moved && Math.abs(pointerX - handle.pressPointerX)
                    < Application.styleHints.startDragDistance)
                return
            handle.moved = true
            const t = secondsForPointerX(pointerX)
            if (handle.leansRight)
                handle.panel.workAreaDragIn = Math.max(0, Math.min(t, handle.pressOut - handle.minSeconds))
            else
                handle.panel.workAreaDragOut = Math.max(t, handle.pressIn + handle.minSeconds)
            handle.panel.workAreaDragging = true
        }
        onReleased: {
            if (handle.moved)
                EditorState.setWorkArea(handle.panel.workAreaDragIn, handle.panel.workAreaDragOut)
            handle.panel.workAreaDragging = false
            handle.panel.snapGuideSeconds = -1
            handle.moved = false
        }
        onCanceled: {
            handle.panel.workAreaDragging = false
            handle.panel.snapGuideSeconds = -1
            handle.moved = false
        }
    }
}
