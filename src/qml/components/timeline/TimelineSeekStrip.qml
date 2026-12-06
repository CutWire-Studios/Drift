import QtQuick
import QtQuick.Controls.Basic
import Drift

// Pinned ruler and bookmark strip. Stays under the playhead head so a drag on the
// head wins, and follows vertical scroll so it never leaves the viewport.
Item {
    id: seekStrip

    property var panel
    property Flickable view
    property bool playheadDragging: false

    width: parent.width
    y: view.contentY
    z: 2
    height: Theme.timelineRulerHeight + Theme.timelineBookmarkRowHeight

    TimelineSeekStripFill { }
    TimelineSeekStripEdge { }

    MouseArea {
        id: rulerScrub
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        preventStealing: true
        // Leave room for the playhead head so its drag can start first.
        z: 1

        // Edge autoscroll while held near the pane edge, so a seek is not limited to what is
        // on screen. sceneX is kept so the timer can re-resolve the pointer after the view moves.
        property real pointerSceneX: 0

        function scrubTo(x) {
            const raw = Math.max(0, x) / seekStrip.panel.pxPerSecond
            const snapped = EditorState.snapTime(raw)
            // The playhead is among its own snap targets, so a scrub near where it already
            // sits snaps to itself; that is not a snap worth showing.
            seekStrip.panel.snapGuideSeconds = EditorState.snapEnabled
                    && Math.abs(snapped - raw) > 0.0005
                    && Math.abs(snapped - EditorState.playheadSeconds) > 0.0005 ? snapped : -1
            EditorState.playheadSeconds = snapped
        }

        Timer {
            interval: 16
            repeat: true
            running: rulerScrub.pressed && typeof seekStrip.panel.dragEdgeScroll === "function"
            onTriggered: {
                const panel = seekStrip.panel
                const px = rulerScrub.mapFromItem(null, rulerScrub.pointerSceneX, 0).x
                         - panel.timelineViewX
                const edgeX = Math.min(48, panel.timelineViewW * 0.25)
                let dx = 0
                if (px < edgeX)
                    dx = -Math.min(24, 6 + (edgeX - px) * 0.4)
                else if (px > panel.timelineViewW - edgeX)
                    dx = Math.min(24, 6 + (px - (panel.timelineViewW - edgeX)) * 0.4)
                if (dx === 0)
                    return
                if (panel.dragEdgeScroll(dx, 0).x !== 0)
                    rulerScrub.scrubTo(rulerScrub.mapFromItem(null, rulerScrub.pointerSceneX, 0).x)
            }
        }

        // Seeking is not a selection change: scrubbing to look at a
        // different point used to drop the clip you were editing.
        onPressed: (mouse) => {
            seekStrip.panel.forceActiveFocus()
            seekStrip.panel.beginPlayheadSeek()
            pointerSceneX = mapToItem(null, mouse.x, 0).x
            scrubTo(mouse.x)
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            pointerSceneX = mapToItem(null, mouse.x, 0).x
            scrubTo(mouse.x)
        }
        onReleased: {
            seekStrip.panel.snapGuideSeconds = -1
            seekStrip.panel.endPlayheadSeek()
        }
        onCanceled: {
            seekStrip.panel.snapGuideSeconds = -1
            seekStrip.panel.endPlayheadSeek()
        }
        // MouseArea would otherwise swallow wheel and block Ctrl-zoom.
        onWheel: (wheel) => seekStrip.panel.handleTimelineWheel(wheel)

        ThemedToolTip {
            text: qsTr("Click or drag to seek")
            visible: rulerScrub.containsMouse && !rulerScrub.pressed
                     && !seekStrip.playheadDragging
        }
    }

    TimelineRuler {
        panel: seekStrip.panel
        view: seekStrip.view
    }

    Item {
        id: bookmarkRow
        y: Theme.timelineRulerHeight
        width: parent.width
        height: Theme.timelineBookmarkRowHeight
        z: 2

        readonly property int renameIndex: markerNameEditor.visible ? markerNameEditor.bookmarkIndex : -1

        Repeater {
            model: EditorState.bookmarks
            delegate: TimelineBookmarkMarker {
                row: bookmarkRow
                panel: seekStrip.panel
                stemHeight: Math.max(height, seekStrip.view.height - Theme.timelineRulerHeight)
                onContextMenu: (atPointer, anchor, ax, ay, bookmarkIndex, label, seconds, color) => {
                    bookmarkContextMenu.bookmarkIndex = bookmarkIndex
                    bookmarkContextMenu.bookmarkLabel = label
                    bookmarkContextMenu.bookmarkSeconds = seconds
                    bookmarkContextMenu.bookmarkColor = color
                    if (atPointer)
                        bookmarkContextMenu.popup(anchor, ax, ay)
                    else
                        bookmarkContextMenu.popup()
                }
                onRenameRequested: (bookmarkIndex, label) => seekStrip.openRename(bookmarkIndex, label)
            }
        }

        TimelineBookmarkContextMenu {
            id: bookmarkContextMenu
            onRenameRequested: (index, label) => seekStrip.openRename(index, label)
        }
    }

    TimelineBakeStrip {
        visible: EditorState.activeSequenceId === ""
        y: parent.height - height - 1
        width: parent.width
        z: 3
        panel: seekStrip.panel
        onManageRequested: ShellBridge.navigate("dialog:bakes")
    }

    function openRename(index, label) {
        const mark = EditorState.bookmarks[index]
        if (!mark)
            return
        const markerX = mark.seconds * panel.pxPerSecond
        if (markerX < view.contentX || markerX > view.contentX + view.width - markerNameEditor.width)
            view.contentX = Math.max(0, markerX - view.width / 2)
        markerNameEditor.anchorSeconds = mark.seconds
        markerNameEditor.markerColor = mark.color || Theme.c.timelineBookmarkMarker.foreground
        markerNameEditor.edit(index, label)
    }

    Connections {
        target: EditorState
        function onBookmarkNameEditRequested(index) {
            const mark = EditorState.bookmarks[index]
            if (seekStrip.visible && mark)
                seekStrip.openRename(index, mark.label)
        }
    }

    TimelineMarkerNameEditor {
        id: markerNameEditor
        parent: bookmarkRow
        property real anchorSeconds: 0
        x: Math.max(seekStrip.view.contentX, Math.min(anchorSeconds * seekStrip.panel.pxPerSecond + 10,
                   seekStrip.view.contentX + seekStrip.view.width - width))
        y: 0
        labelColor: Theme.c.timelineBookmarkMarker.border
        labelFontFamily: Theme.fontFamily
        labelFontSize: Theme.fontSizeSm
        onNameAccepted: (index, label) => {
            const mark = EditorState.bookmarks[index]
            if (mark && mark.seconds === anchorSeconds && mark.label === initialLabel)
                EditorState.updateBookmark(index, mark.seconds, label)
        }
    }

    TimelineBookmarkLaneHighlight {
        pxPerSecond: panel.pxPerSecond
    }
}
