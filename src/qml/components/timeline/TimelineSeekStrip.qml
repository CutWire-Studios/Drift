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

    TimelineRegionBar {
        panel: seekStrip.panel
        playheadDragging: seekStrip.playheadDragging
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
        z: 4

        readonly property int renameIndex: markerNameEditor.visible ? markerNameEditor.bookmarkIndex : -1

        Repeater {
            model: EditorState.bookmarks
            delegate: TimelineBookmarkMarker {
                row: bookmarkRow
                panel: seekStrip.panel
                renaming: bookmarkRow.renameIndex === index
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
        height: Theme.timelineBookmarkRowHeight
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
        panel: seekStrip.panel
    }

    // The saved work area's body has its own move target. It deliberately excludes both end
    // grips, which own resize, and sits below bookmark labels so marker gestures still win.
    MouseArea {
        id: regionMoveArea
        readonly property real handleInset: 12
        property bool moved: false
        property real pressPointerX: 0
        property real pressIn: 0
        property real pressOut: 0

        visible: seekStrip.panel.shownWorkAreaActive
        enabled: visible && width > 0 && !seekStrip.playheadDragging
        x: seekStrip.panel.shownWorkAreaIn * seekStrip.panel.pxPerSecond + handleInset
        y: Theme.timelineRulerHeight
        width: Math.max(0, (seekStrip.panel.shownWorkAreaOut
                            - seekStrip.panel.shownWorkAreaIn) * seekStrip.panel.pxPerSecond
                           - handleInset * 2)
        height: Theme.timelineBookmarkRowHeight
        z: 3
        hoverEnabled: true
        preventStealing: true
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor

        function pointerXFor(mouse) {
            return regionMoveArea.x + mouse.x
        }
        onPressed: (mouse) => {
            pressPointerX = pointerXFor(mouse)
            pressIn = EditorState.workAreaInSeconds
            pressOut = EditorState.workAreaOutSeconds
            moved = false
            seekStrip.panel.workAreaDragIn = pressIn
            seekStrip.panel.workAreaDragOut = pressOut
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            const pointerX = pointerXFor(mouse)
            if (!moved && Math.abs(pointerX - pressPointerX)
                    < Application.styleHints.startDragDistance)
                return
            moved = true
            const length = pressOut - pressIn
            const desired = Math.max(0, pressIn
                                     + (pointerX - pressPointerX) / seekStrip.panel.pxPerSecond)
            const snapped = seekStrip.panel.snapClipStart(desired, length, "")
            seekStrip.panel.workAreaDragIn = Math.max(0, snapped.start)
            seekStrip.panel.workAreaDragOut = seekStrip.panel.workAreaDragIn + length
            seekStrip.panel.snapGuideSeconds = snapped.guide
            seekStrip.panel.workAreaDragging = true
        }
        onReleased: {
            if (moved) {
                EditorState.setWorkArea(seekStrip.panel.workAreaDragIn,
                                        seekStrip.panel.workAreaDragOut)
                seekStrip.panel.beginPlayheadSeek()
                EditorState.playheadSeconds = seekStrip.panel.workAreaDragIn
                seekStrip.panel.endPlayheadSeek()
            }
            seekStrip.panel.workAreaDragging = false
            seekStrip.panel.snapGuideSeconds = -1
            moved = false
        }
        onCanceled: {
            seekStrip.panel.workAreaDragging = false
            seekStrip.panel.snapGuideSeconds = -1
            moved = false
        }
    }

    // Match the playhead's stable cursor ownership: both handles feed one application-level
    // request, and a held press keeps it latched when the live edge moves away from the pointer.
    TimelineCursorRequest {
        kind: "trackResizeH"
        active: workAreaInHandle.cursorActive || workAreaOutHandle.cursorActive
    }

    TimelineRegionHandle {
        id: workAreaInHandle
        // Reparent above the seek strip: child z values cannot overtake the playhead sibling.
        parent: seekStrip.parent
        panel: seekStrip.panel
        visible: seekStrip.panel.shownWorkAreaActive
        enabled: !seekStrip.playheadDragging
        leansRight: true
        x: seekStrip.panel.shownWorkAreaIn * seekStrip.panel.pxPerSecond
        y: seekStrip.y + Theme.timelineRulerHeight
        z: 4
    }
    TimelineRegionHandle {
        id: workAreaOutHandle
        parent: seekStrip.parent
        panel: seekStrip.panel
        visible: seekStrip.panel.shownWorkAreaActive
        enabled: !seekStrip.playheadDragging
        leansRight: false
        x: seekStrip.panel.shownWorkAreaOut * seekStrip.panel.pxPerSecond - width
        y: seekStrip.y + Theme.timelineRulerHeight
        z: 4
    }
}
