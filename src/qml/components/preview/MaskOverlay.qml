import QtQuick
import Drift

// Mask editor: direct manipulation of the selected clip's mask layers. Geometry is driven by
// PreviewToolHost, which mirrors the canvas rect here so grips on a mask that runs past a canvas
// edge stay drawn and grabbable.
//
// Mask coordinates are normalized to the *host clip's* frame, not the canvas: the coverage map is
// rasterized at the layer's size and sampled at the layer's UV, so a mask travels with the clip's
// transform. That is why everything below hangs off `clipFrame`, an Item placed and rotated to
// match the clip, rather than off this root.
Item {
    id: root

    // One resolved snapshot from AppController::maskEditorState(), so the host rect, the layer
    // list and which layer is selected can never be out of step with each other.
    property maskEditorState editorState
    // The host frame mask coordinates are normalized to.
    readonly property previewBox frame: editorState.frame
    readonly property list<maskLayerView> layers: editorState.layers
    readonly property bool hasFrame: frame.hasFrame

    // True while a grip or body drag is running. Refreshing mid-drag would destroy the delegate
    // that owns the active grab, exactly as in TransformManip.
    property bool interacting: false

    readonly property real canvasW: Math.max(1, frame.canvasWidth || 1)
    readonly property real canvasH: Math.max(1, frame.canvasHeight || 1)
    readonly property real sx: root.width / canvasW
    readonly property real sy: root.height / canvasH

    function refreshOverlay() {
        // Hidden: onVisibleChanged catches up when shown.
        if (!visible || interacting)
            return
        // Playhead ticks ~60 Hz; rebuilding grips every tick during playback is wasted work.
        if (EditorState.playing)
            return
        const next = EditorState.preview.maskEditorState()
        editorState = next
        const layers = next.layers
        // Delegates read their values from here by index; the models below are only swapped
        // when the set of layers changes, so a value edit does not recreate the grips.
        layerValues = layers
        const signature = layers.map(l => l.track + ":" + l.clip + ":" + (l.mask.shape || ""))
                                .join("|")
        if (signature === layerSignature)
            return
        layerSignature = signature
        // Set imperatively for the same reason TransformManip does: binding the model
        // re-enters when tracksChanged fires during delegate setup.
        layerModel = layers
        maskRepeater.model = layers
    }

    property list<maskLayerView> layerValues
    property list<maskLayerView> layerModel
    property string layerSignature: ""

    // The selected, editable polygon: PathEditor edits its outline.
    readonly property var polygonLayer: layerValues.find(l => l.selected
                                                              && l.mask.shape === "freeform"
                                                              && l.mask.enabled !== false) || null

    function endInteraction() {
        EditorState.masking.editSession.commit()
        interacting = false
        Qt.callLater(refreshOverlay)
    }

    onVisibleChanged: if (visible) refreshOverlay()
    Component.onCompleted: {
        ShellBridge.registerActionHandler(root)
        refreshOverlay()
    }
    Component.onDestruction: ShellBridge.unregisterActionHandler(root)

    Connections {
        target: EditorState
        function onTracksChanged() { root.refreshOverlay() }
        function onClipPropertiesPreviewed(trackIndex, clipIndex, keys) {
            for (const k of keys) {
                if (k.startsWith("mask.") || k === "positionX" || k === "positionY" || k === "scaleX"
                        || k === "scaleY" || k === "rotation" || k === "rotationX"
                        || k === "rotationY" || k === "z" || k === "perspective") {
                    root.refreshOverlay()
                    return
                }
            }
        }
        function onSelectionChanged() { root.refreshOverlay() }
        function onSelectedClipDataChanged() { root.refreshOverlay() }
        // A scrub moves the playhead per scroll event; catch up once when it ends.
        function onPlayheadSecondsChanged() {
            if (!EditorState.scrubbing)
                root.refreshOverlay()
        }
        function onScrubbingChanged() {
            if (!EditorState.scrubbing)
                root.refreshOverlay()
        }
        function onPlayingChanged() {
            if (!EditorState.playing)
                root.refreshOverlay()
        }
    }

    // The clip's destination rect on the canvas, rotated with it. Mask boxes are children so QML
    // composes the two rotations instead of this file doing it by hand.
    Item {
        id: clipFrame
        visible: root.hasFrame

        TransformOverlaySnapGuide {
            alongX: true
            position: EditorState.masking.editSession.snapGuideX >= 0
                      ? EditorState.masking.editSession.snapGuideX * clipFrame.width : -1
        }
        TransformOverlaySnapGuide {
            alongX: false
            position: EditorState.masking.editSession.snapGuideY >= 0
                      ? EditorState.masking.editSession.snapGuideY * clipFrame.height : -1
        }

        x: (root.frame.x || 0) * root.sx
        y: (root.frame.y || 0) * root.sy
        width: Math.max(1, (root.frame.width || root.canvasW) * root.sx)
        height: Math.max(1, (root.frame.height || root.canvasH) * root.sy)
        transformOrigin: Item.Center
        // A tilted clip frame goes through the clip's perspective instead of the flat spin.
        readonly property bool is3d: (root.frame.rotationX || 0) !== 0
                                     || (root.frame.rotationY || 0) !== 0
                                     || (root.frame.z || 0) !== 0
                                     || root.frame.hasAnchorX || root.frame.hasAnchorY
        // Moved by a transform layer: composed through that parent as well, flat or not.
        readonly property bool hasParent: root.frame.parentActive === true
        rotation: is3d || hasParent ? 0 : (root.frame.rotation || 0)
        transform: Matrix4x4 {
            matrix: {
                if (!(clipFrame.is3d || clipFrame.hasParent))
                    return Qt.matrix4x4()
                // clipPoseMatrix places the clip through the scene camera at the playhead.
                Reactive.dependsOn(EditorState.playheadSeconds)
                Reactive.dependsOn(EditorState.tracksRevision)
                return EditorState.preview.clipPoseMatrix(root.frame, root.frame.x || 0,
                                                          root.frame.y || 0,
                                                          root.frame.width || root.canvasW,
                                                          root.frame.height || root.canvasH,
                                                          root.frame.rotation || 0,
                                                          root.sx, root.sy)
            }
        }

        // The clip's own bounds, so it is obvious what the mask coordinates are relative to.
        MaskOverlayClipBounds { }

        Repeater {
            id: maskRepeater

            delegate: Item {
                id: maskBox
                required property int index
                required property maskLayerView modelData
                readonly property maskLayerView layerEntry: index < root.layerValues.length ? root.layerValues[index] : modelData

                readonly property bool isSelected: layerEntry.selected
                readonly property maskView maskData: layerEntry.mask
                readonly property int layerTrack: layerEntry.track
                readonly property int layerClip: layerEntry.clip

                // Bars ignores x/y/w entirely — it is two full-width bands whose height comes from
                // h — so a centred box with corner grips would be a lie. It draws its real bands
                // below and is edited from the inspector.
                readonly property bool isBars: maskData.shape === "bars"
                // Freeform ignores x/y/w/h too: the points are the shape. Its box is their
                // bounding rect, shown for reference, and it is edited vertex by vertex — bbox
                // grips would appear to do something and do nothing.
                readonly property bool isFreeform: maskData.shape === "freeform"
                // Split is a seam: only x, y and rotation mean anything. Its box is a strip along
                // the seam, so the body drag and the rotate handle sit on the line itself.
                readonly property bool isSplit: maskData.shape === "split"
                readonly property bool editable: !isBars && !isFreeform && maskData.enabled !== false
                readonly property bool movable: editable
                                                || (isFreeform && maskData.enabled !== false)

                readonly property string layerId: layerEntry.id
                readonly property var session: EditorState.masking.editSession
                // True while a handle drag on this mask is running: the session then holds the
                // geometry, since the refreshed model is skipped until the drag ends.
                readonly property bool live: session.active && session.clipId === layerId

                // Bounding rect of the polygon's vertices, in normalized clip-frame units.
                readonly property bool usesPointBounds: maskBox.isFreeform && layerEntry.hasBounds

                readonly property real mx: live ? session.liveX
                        : (usesPointBounds ? layerEntry.boundsX : (maskData.x || 0))
                readonly property real my: live ? session.liveY
                        : (usesPointBounds ? layerEntry.boundsY : (maskData.y || 0))
                readonly property real mw: live ? session.liveW
                        : (usesPointBounds ? layerEntry.boundsW : (maskData.w || 0))
                readonly property real mh: live ? session.liveH
                        : (usesPointBounds ? layerEntry.boundsH : (maskData.h || 0))

                visible: !maskBox.isBars
                x: isSplit ? mx * clipFrame.width - width / 2 : (mx - mw / 2) * clipFrame.width
                y: isSplit ? my * clipFrame.height - height / 2 : (my - mh / 2) * clipFrame.height
                width: isSplit ? Theme.spacingLg * 2 : Math.max(1, mw * clipFrame.width)
                height: isSplit ? Math.hypot(clipFrame.width, clipFrame.height)
                               : Math.max(1, mh * clipFrame.height)
                transformOrigin: Item.Center
                // A freeform's box is derived from its (already absolute) points, so rotating it
                // here would double-apply the rotation the rasterizer does.
                rotation: maskBox.isFreeform
                          ? 0 : (maskBox.live ? maskBox.session.liveRotation : (maskData.rotation || 0))
                // The selected entry sits on top so its grips win hit-testing over the outlines of
                // entries behind it.
                z: maskBox.isSelected ? 100 : 0

                // Arrow keys nudge the selected mask; Shift makes the step coarse. Focus is taken
                // explicitly on click, never bound to selection — a rebuild would otherwise steal
                // it from the properties panel.
                Keys.onPressed: function(event) {
                    if (!maskBox.isSelected || !maskBox.movable)
                        return
                    let dx = 0
                    let dy = 0
                    switch (event.key) {
                    case Qt.Key_Left:  dx = -1; break
                    case Qt.Key_Right: dx = 1; break
                    case Qt.Key_Up:    dy = -1; break
                    case Qt.Key_Down:  dy = 1; break
                    default: return
                    }
                    maskBox.session.nudge(maskBox.layerId, dx, dy,
                                          (event.modifiers & Qt.ShiftModifier) !== 0,
                                          clipFrame.width, clipFrame.height)
                    event.accepted = true
                }

                // The mask outline. Ellipse and the ornamental shapes are drawn as their bounding
                // box plus a hint, rather than reproducing the rasterizer's geometry in QML — the
                // point of the box is the handles, and the real shape is visible in the composite
                // behind it.
                MaskOverlayOutline {
                    visible: !maskBox.isSplit
                    selected: maskBox.isSelected
                    enabledMask: maskBox.maskData.enabled !== false
                    shape: maskBox.maskData.shape || ""
                    roundness: maskBox.maskData.roundness || 0
                }

                // Feather reaches beyond the shape's edge, so show how far. Drawn outside so it
                // reads as "the edge fades out to here".
                MaskOverlayFeatherRing {
                    visible: !maskBox.isSplit && selected && feather > 0
                    selected: maskBox.isSelected
                    feather: maskBox.maskData.feather || 0
                    scaleX: root.sx
                    scaleY: root.sy
                    shape: maskBox.maskData.shape || ""
                    roundness: maskBox.maskData.roundness || 0
                }

                Item {
                    parent: clipFrame
                    anchors.fill: parent
                    visible: maskBox.isSplit && maskBox.maskData.enabled !== false

                    MaskOverlaySplitSide {
                        anchors.fill: parent
                        selected: maskBox.isSelected
                        seamX: maskBox.mx * clipFrame.width
                        seamY: maskBox.my * clipFrame.height
                        angle: maskBox.live ? maskBox.session.liveRotation : (maskBox.maskData.rotation || 0)
                    }
                }

                MaskOverlayFeatherHandle {
                    mask: maskBox
                    frame: clipFrame
                    scaleX: root.sx
                }

                MaskOverlayRoundnessHandle {
                    mask: maskBox
                    frame: clipFrame
                }

                TapHandler {
                    onTapped: {
                        EditorState.selectClip(maskBox.layerTrack, maskBox.layerClip)
                        maskBox.forceActiveFocus()
                    }
                }

                // Body move. The pointer is read in scene coordinates and mapped into clipFrame,
                // which is the frame mask coordinates are normalized to. Going through the
                // transform chain is what makes this rotation-proof: there are two rotations
                // stacked here (the host clip's on clipFrame, the mask's own on this box), and
                // mapFromItem unwinds both. DragHandler.translation would arrive in the rotated
                // box's axes instead, and undoing that by hand sent a rotated mask sideways.
                //
                // The mask's own rotation must not enter the delta at all: dragging a rotated box
                // still means "follow the cursor".
                DragHandler {
                    id: bodyDrag
                    target: null
                    enabled: maskBox.movable && maskBox.isSelected && !maskBox.isFreeform

                    onActiveChanged: {
                        if (active) {
                            // Taken at activation rather than at the press, so the drag threshold
                            // is not replayed as a jump.
                            const p = clipFrame.mapFromItem(null,
                                                            bodyDrag.centroid.scenePosition.x,
                                                            bodyDrag.centroid.scenePosition.y)
                            if (!maskBox.session.begin(maskBox.layerId, clipFrame.width,
                                                       clipFrame.height))
                                return
                            maskBox.session.beginBody(p.x / Math.max(1, clipFrame.width),
                                                      p.y / Math.max(1, clipFrame.height))
                            root.interacting = true
                            maskBox.forceActiveFocus()
                        } else {
                            root.endInteraction()
                        }
                    }

                    onCentroidChanged: {
                        if (!active)
                            return
                        const p = clipFrame.mapFromItem(null,
                                                        bodyDrag.centroid.scenePosition.x,
                                                        bodyDrag.centroid.scenePosition.y)
                        // Ctrl bypasses snapping. Alt is unusable here — the window manager takes
                        // it for window drags on Linux.
                        maskBox.session.moveBody(p.x / Math.max(1, clipFrame.width),
                                                 p.y / Math.max(1, clipFrame.height),
                                                 (bodyDrag.centroid.modifiers & Qt.ControlModifier) !== 0)
                    }
                }

                // Rotation handle, 28px above the box.
                MaskOverlayRotateHandle {
                    mask: maskBox
                    frame: clipFrame
                    overlay: root
                }

                IconButton {
                    visible: maskBox.editable && !maskBox.isSplit && maskBox.isSelected && !root.interacting
                    x: maskBox.width + Theme.spacingMd
                    y: -height - Theme.spacingMd
                    rotation: -maskBox.rotation
                    glyph: maskBox.maskData.lockAspect ? Theme.icons.lock : Theme.icons.lockOpen
                    tooltip: maskBox.maskData.lockAspect ? qsTr("Unlock aspect ratio") : qsTr("Lock aspect ratio")
                    active: !!maskBox.maskData.lockAspect
                    buttonSize: 24
                    iconSize: Theme.iconSizeSm
                    variant: "ghost"
                    onClicked: EditorState.masking.setMaskProperty(maskBox.layerTrack, maskBox.layerClip,
                                                                   "lockAspect", !maskBox.maskData.lockAspect)
                }

                // Resize grips — the same frame the canvas crop tool and TransformManip use.
                Repeater {
                    model: (maskBox.editable && !maskBox.isSplit && maskBox.isSelected)
                           ? [
                               { dx: -1, dy:  0, cursor: Qt.SizeHorCursor },
                               { dx:  1, dy:  0, cursor: Qt.SizeHorCursor },
                               { dx:  0, dy: -1, cursor: Qt.SizeVerCursor },
                               { dx:  0, dy:  1, cursor: Qt.SizeVerCursor },
                               { dx: -1, dy: -1, cursor: Qt.SizeFDiagCursor },
                               { dx:  1, dy:  1, cursor: Qt.SizeFDiagCursor },
                               { dx:  1, dy: -1, cursor: Qt.SizeBDiagCursor },
                               { dx: -1, dy:  1, cursor: Qt.SizeBDiagCursor }
                           ]
                           : []

                    delegate: MaskOverlayResizeGrip {
                        mask: maskBox
                        frame: clipFrame
                        overlay: root
                    }
                }
            }
        }

        // Bars, drawn as the two full-width bands it actually is. It has no bounding box to
        // grip: the rasterizer ignores x, y, w and rotation outright and derives both bands from
        // `h` alone, so a centred box with corner grips would be a lie. The one thing that does
        // mean something is the band edge, so that is what is draggable.
        Repeater {
            model: root.layerModel

            delegate: Item {
                id: barsEntry
                required property int index
                required property maskLayerView modelData
                readonly property maskLayerView layerEntry: index < root.layerValues.length ? root.layerValues[index] : modelData
                readonly property maskView maskData: layerEntry.mask
                readonly property bool isSelected: layerEntry.selected
                readonly property string layerId: layerEntry.id
                readonly property var session: EditorState.masking.editSession
                readonly property bool live: session.active && session.clipId === layerId
                anchors.fill: parent
                visible: maskData.shape === "bars" && maskData.enabled !== false

                // Live override during a drag, so the bands track the cursor without waiting for
                // the model to come back.
                readonly property real mh: live ? session.liveH : (maskData.h || 0)
                // barH in the rasterizer is h * canvasHeight * 0.5, applied at both edges.
                readonly property real bandH: Math.max(1, mh * 0.5 * clipFrame.height)

                TapHandler {
                    onTapped: EditorState.selectClip(modelData.track, modelData.clip)
                }

                Repeater {
                    model: 2
                    delegate: Item {
                        id: band
                        required property int index
                        readonly property bool atTop: band.index === 0
                        width: clipFrame.width
                        height: barsEntry.bandH
                        y: atTop ? 0 : clipFrame.height - barsEntry.bandH

                        MaskOverlayBarBand {
                            selected: barsEntry.isSelected
                        }

                        // The inner edge — the one `h` actually moves. Drawn as a bar rather than
                        // a dot because it spans the whole width, like the thing it resizes.
                        MaskOverlayBarEdge {
                            atTop: band.atTop
                            bars: barsEntry
                            frame: clipFrame
                            overlay: root
                        }
                    }
                }
            }
        }
    }

    // Nothing to manipulate: no clip under the playhead, or the clip has no mask layers.
    MaskOverlayEmptyHint {
        visible: !root.hasFrame || root.layers.length === 0
        hasFrame: root.hasFrame
    }

    // The selected polygon's outline: points, handles, pen and marquee. Hosted here because the
    // clip frame and which layer is selected are resolved here.
    PathEditor {
        id: pathEditor
        anchors.fill: parent
        z: 400
        backend: "mask"
        visible: root.polygonLayer !== null && root.hasFrame
        clipId: root.polygonLayer ? root.polygonLayer.id : ""
        frameData: root.frame
        animated: !!root.polygonLayer && (root.polygonLayer.mask.pathKeyCount || 0) > 0
    }

    // Esc reverts a grip drag in flight; Main routes it here before any key event.
    readonly property string scope: "global"
    readonly property int priority: 0
    function handleAction(id) {
        if (id !== "clearSelection" || !visible || !EditorState.drag.interacting)
            return false
        EditorState.drag.cancel()
        return true
    }
}
