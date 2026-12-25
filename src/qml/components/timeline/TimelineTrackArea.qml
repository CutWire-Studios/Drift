import QtQuick
import Drift

// One track's clips on the scene-graph renderer: TimelineTrackClips draws every clip in the
// viewport and owns the body gestures, and a TimelineClipItem overlay exists only for the clips
// that need trim handles, fade dots or the context menu right now. The panel's policy for where a
// moved clip lands stays here, in QML, shared by the desktop and Android panels.
Item {
    id: area

    // Owning panel (TimelinePanel or AndroidTimeline) and its track column, as TimelineClipItem
    // takes them.
    property var panel
    property var timelineColumn
    property int trackIndex: -1
    property var viewState
    property bool touchMode: false
    // Off for a hidden effect lane, which stripes itself as a whole.
    property bool dimHidden: true
    readonly property bool dragging: renderer.dragging

    readonly property var trackData: panel && panel.tracks && trackIndex >= 0
                                     && trackIndex < panel.tracks.length
                                     ? panel.tracks[trackIndex] : ({})

    property real lastPreviewDesired: -1
    property int lastPreviewTrack: -1

    TimelineTrackClips {
        id: renderer
        anchors.fill: parent
        viewState: area.viewState
        clipsModel: EditorState.clipsModel(area.trackIndex)
        trackIndex: area.trackIndex
        trackType: area.trackData.type || ""
        clipDisplay: area.trackData.clipDisplay !== undefined ? area.trackData.clipDisplay : 1
        showChannelWaveforms: area.trackData.showChannelWaveforms === true
        trackDimmed: area.dimHidden && (area.trackData.hidden === true
                     || (area.trackData.type === "audio" && area.trackData.muted === true))
        editor: EditorState
        assets: AssetLibrary
        haptics: Haptics
        // Only marks the item accessible so Qt Quick lists it; the clips it draws are exposed as
        // its children from C++ (TimelineTrackItem::installAccessibility).
        Accessible.role: Accessible.Grouping

        onMoveStarted: (clipIndex) => {
            area.lastPreviewDesired = -1
            area.lastPreviewTrack = -1
            area.panel.beginMoveFollow(area.trackIndex, clipIndex)
        }
        onMoveUpdated: (clipIndex, rect, dx, dy) => {
            const info = renderer.clipInfo(clipIndex)
            const desired = Math.max(0, (rect.x - Theme.clipSelectionRingWidth) / area.panel.pxPerSecond)
            const pos = renderer.mapToItem(area.timelineColumn, rect.x + rect.width / 2,
                                             rect.y + rect.height / 2)
            const moveTarget = area.opensNewTrack(info) ? area.panel.moveTargetAtY(pos.y) : null
            if (moveTarget && moveTarget.newTrack) {
                // Encoded below -1 so a hop between the top and bottom slots still refreshes.
                const slot = -2 - moveTarget.insertIndex
                renderer.setDragRowTop(NaN)
                area.panel.updateMoveFollow(dx, dy)
                if (Math.abs(desired - area.lastPreviewDesired) * area.panel.pxPerSecond >= 1
                        || slot !== area.lastPreviewTrack) {
                    area.lastPreviewDesired = desired
                    area.lastPreviewTrack = slot
                    area.panel.moveDropKind = info.kind
                    area.panel.showNewTrackLanding(moveTarget.insertIndex, desired, info.duration, info.id)
                }
                return
            }
            const targetTrack = moveTarget ? moveTarget.track : area.panel.trackIndexAtY(pos.y)
            const effTrack = targetTrack >= 0 ? targetTrack : area.trackIndex
            // Seat the clip in the row it would land in, so it moves a whole track at a time.
            // Nested lanes keep the free-floating clip; their strips are too thin to seat it in.
            const inLane = moveTarget && moveTarget.lane >= 0
            if (inLane || typeof area.panel.trackOffsetY !== "function") {
                renderer.setDragRowTop(NaN)
                area.panel.updateMoveFollow(dx, dy)
            } else {
                const rowTop = renderer.mapFromItem(area.timelineColumn, 0,
                                                    area.panel.trackOffsetY(effTrack)).y
                               + Theme.clipSelectionRingWidth
                renderer.setDragRowTop(rowTop)
                area.panel.updateMoveFollow(dx, rowTop - Theme.clipSelectionRingWidth)
            }
            if (Math.abs(desired - area.lastPreviewDesired) * area.panel.pxPerSecond >= 1
                    || effTrack !== area.lastPreviewTrack) {
                area.lastPreviewDesired = desired
                area.lastPreviewTrack = effTrack
                area.panel.dropCreatesNewTrack = false
                area.panel.showLandingPreview(effTrack, desired, info.duration, info.id)
            }
        }
        onMoveCanceled: {
            area.panel.clearMoveFollow()
            area.panel.clearLandingPreview()
            area.endMovePreview()
        }
        onMoveFinished: (clipIndex, rect) => area.finishMove(clipIndex, rect)
        onContextMenuRequested: (clipIndex) => area.openContextMenu(clipIndex)
        onKeyframeMenuRequested: (clipIndex, seconds) => area.openKeyframeMenu(clipIndex, seconds)
        onToggleSelectionRequested: (clipIndex) => area.panel.toggleInSelection(area.trackIndex, clipIndex)
        onLiftedChanged: {
            if (typeof area.panel.setScrollLocked === "function")
                area.panel.setScrollLocked(renderer.lifted)
        }
        // The slip tool is desktop-only: AndroidTimeline has no timelineTool, so this stays false.
        slipTool: !!area.panel && area.panel.timelineTool === "slip"
        onSlipStarted: (i) => slip.begin(i)
        onSlipUpdated: (i, dx) => slip.update(dx)
        onSlipFinished: (i, dx, moved) => {
            if (moved)
                slip.update(dx)
            slip.finish(moved)
        }
        onSlipCanceled: slip.cancel()
    }

    TimelineSlipGesture {
        id: slip
        anchors.fill: parent
        panel: area.panel
        renderer: renderer
        trackIndex: area.trackIndex
    }

    // Only plain clips open a track of their own: adjustment and transform clips have lane and
    // transform-row rules below, and the touch-only Android panel has no new-track ghost.
    function opensNewTrack(info) {
        return typeof panel.moveTargetAtY === "function" && info.kind !== "adjustment"
               && info.adjustmentKind !== "transform"
    }

    function endMovePreview() {
        lastPreviewDesired = -1
        lastPreviewTrack = -1
        if (panel.moveDropKind !== undefined)
            panel.moveDropKind = ""
    }

    // Same decision tree the per-clip delegate ran on release, with the indices captured at press.
    function finishMove(originClip, rect) {
        const originTrack = area.trackIndex
        panel.clearMoveFollow()
        panel.clearLandingPreview()
        endMovePreview()

        const info = renderer.clipInfo(originClip)
        // Snapped here, not only in the preview, so the clip lands on the outline it was showing.
        const rawStart = Math.max(0, (rect.x - Theme.clipSelectionRingWidth) / panel.pxPerSecond)
        const newStart = panel.snapClipStart(rawStart, info.duration, info.id).start
        const pos = renderer.mapToItem(timelineColumn, rect.x + rect.width / 2,
                                         rect.y + rect.height / 2)
        // The same resolution the drag preview used, so the clip lands where it was showing.
        const moveTarget = opensNewTrack(info) ? panel.moveTargetAtY(pos.y) : null
        if (moveTarget && moveTarget.newTrack) {
            EditorState.moveClipToNewTrack(originTrack, originClip, moveTarget.insertIndex, newStart)
            return
        }
        const target = moveTarget ? moveTarget
                     : typeof panel.dropTargetAtY === "function"
                     ? panel.dropTargetAtY(pos.y)
                     : { "track": panel.trackIndexAtY(pos.y), "lane": -1 }
        const isAdjustment = info.kind === "adjustment"
        const wasInLane = panel.tracks[originTrack].isAdjustmentLane === true
        // Transform clips live on transform rows only, and nothing else lands on one; the C++
        // side (Track::acceptsClip) refuses the rest too, this just keeps the clip in its row.
        const isTransform = info.adjustmentKind === "transform"
        const targetIsTransform = target.track >= 0 && target.lane < 0
                                  && panel.tracks[target.track].isTransformLayer === true
        if (isTransform || targetIsTransform) {
            if (isTransform && targetIsTransform && target.track !== originTrack)
                EditorState.moveClipToTrack(originTrack, originClip, target.track, newStart)
            else
                EditorState.moveClip(originTrack, originClip, newStart)
        } else if (isAdjustment && target.lane >= 0) {
            if (target.lane !== originTrack)
                EditorState.moveClipToTrack(originTrack, originClip, target.lane, newStart)
            else
                EditorState.moveClip(originTrack, originClip, newStart)
        } else if (isAdjustment && target.track >= 0
                   && panel.tracks[target.track].type !== "adjustment") {
            EditorState.moveAdjustmentToLane(originTrack, originClip, target.track, newStart)
        } else if (isAdjustment && wasInLane && target.track < 0) {
            EditorState.moveAdjustmentToOwnTrack(originTrack, originClip, newStart)
        } else if (target.track >= 0 && target.track !== originTrack) {
            EditorState.moveClipToTrack(originTrack, originClip, target.track, newStart)
        } else {
            EditorState.moveClip(originTrack, originClip, newStart)
        }
    }

    // The clip was selected by the press that asked for this, which already gave it an overlay.
    function openContextMenu(clipIndex) {
        for (let i = 0; i < overlays.count; i++) {
            const item = overlays.itemAt(i) as TimelineClipItem
            if (item && item.clipIndex === clipIndex) {
                item.openContextMenu()
                return
            }
        }
    }

    // The keyframe markers the renderer draws are not clips, so they get their own menu rather
    // than the clip's. Loaded on the first right-click on a marker in this track and dropped
    // again when it closes: a Menu is a Popup, and one per track standing by for a menu nobody
    // opened is a cost the clip menu already decided not to pay.
    property int keyMenuClip: -1
    property real keyMenuSeconds: 0

    function openKeyframeMenu(clipIndex, seconds) {
        keyMenuClip = clipIndex
        keyMenuSeconds = seconds
        const menu = keyframeMenuLoader.item as TimelineKeyframeMenu
        if (menu) {
            menu.openFor(clipIndex, seconds)
            return
        }
        keyframeMenuLoader.active = true
    }

    Loader {
        id: keyframeMenuLoader
        anchors.fill: parent
        active: false
        sourceComponent: Component {
            TimelineKeyframeMenu {
                trackIndex: area.trackIndex
                // Deferred for the same reason the clip menu defers its own unload: the signal
                // arrives inside the Popup's close path.
                onUnloadRequested: Qt.callLater(function() { keyframeMenuLoader.active = false })
            }
        }
        onLoaded: (item as TimelineKeyframeMenu).openFor(area.keyMenuClip, area.keyMenuSeconds)
    }

    Repeater {
        id: overlays
        model: renderer.activeClips
        delegate: TimelineClipItem {
            trackClips: renderer
            panel: area.panel
            timelineColumn: area.timelineColumn
            trackIndex: area.trackIndex
            touchMode: area.touchMode
        }
    }

    // Pills and the VFR badge are drawn by the renderer; their tooltips live here, one per track.
    Loader {
        active: renderer.hoverToolTip.length > 0
        x: renderer.hoverToolTipRect.x
        y: renderer.hoverToolTipRect.y
        width: renderer.hoverToolTipRect.width
        height: renderer.hoverToolTipRect.height
        sourceComponent: ThemedToolTip {
            visible: true
            text: renderer.hoverToolTip
        }
    }

    // Scroll the timeline while a dragged clip is held near an edge.
    Timer {
        interval: 16
        repeat: true
        running: renderer.dragging && typeof area.panel.dragEdgeScroll === "function"

        function step(depth) { return Math.min(24, 6 + depth * 0.4) }

        onTriggered: {
            const panel = area.panel
            const px = renderer.dragPointer.x - panel.timelineViewX
            const py = renderer.mapToItem(area.timelineColumn, 0, renderer.dragPointer.y).y
                       + panel.seekHeaderHeight - panel.timelineViewY
            const edgeX = Math.min(48, panel.timelineViewW * 0.25)
            const usableTop = panel.seekHeaderHeight
            const usableH = Math.max(0, panel.timelineViewH - usableTop)
            const edgeY = Math.min(48, usableH * 0.25)
            let dx = 0
            let dy = 0
            if (px < edgeX)
                dx = -step(edgeX - px)
            else if (px > panel.timelineViewW - edgeX)
                dx = step(px - (panel.timelineViewW - edgeX))
            if (edgeY > 0) {
                if (py < usableTop + edgeY)
                    dy = -step(usableTop + edgeY - py)
                else if (py > panel.timelineViewH - edgeY)
                    dy = step(py - (panel.timelineViewH - edgeY))
            }
            if (dx === 0 && dy === 0)
                return
            panel.dragEdgeScroll(dx, dy)
            renderer.refreshDrag()
        }
    }
}
