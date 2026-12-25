import QtQuick
import QtQuick.Shapes
import Drift

// Draws a new rectangle or ellipse mask on the target clip's frame. The drag shows as a dashed
// outline in clip-frame space; the release commits one mask, then the tool drops back to select so
// the new mask's handles (MaskOverlay) take over. The polygon tool is PathEditor's pen on a draft:
// corner points, click-drag for smooth ones, click the first point or press Enter to close.
Item {
    id: root

    property bool interacting: false

    // Snapshot from PreviewController::maskingFrame(): the selection's frame, and whether it is under the
    // playhead. Nothing is placed or accepted while it is not.
    property previewBox editorState
    readonly property bool hasFrame: !!editorState.hasFrame
    // The selection's mask target (MaskingController::maskTarget). Assigned, not bound, so it
    // refreshes on the same signals as editorState.
    property maskTargetView target: ({ kind: "none" })

    readonly property bool drawTool: EditorState.preview.maskingTool === "rect"
                                     || EditorState.preview.maskingTool === "ellipse"

    readonly property bool polyTool: EditorState.preview.maskingTool === "polygon"
    readonly property bool polyActive: polyTool && target.kind !== "none"

    // Set once a press has moved, so a plain click draws nothing.
    property bool drawing: false
    property point dragOrigin: Qt.point(0, 0)
    property rect dragBox: Qt.rect(0, 0, 0, 0)

    readonly property real canvasW: Math.max(1, editorState.canvasWidth || 1)
    readonly property real canvasH: Math.max(1, editorState.canvasHeight || 1)
    readonly property real sx: root.width / canvasW
    readonly property real sy: root.height / canvasH

    function refresh() {
        // Hidden: onVisibleChanged catches up when shown.
        if (!visible || interacting)
            return
        // Playhead ticks ~60 Hz; the frame and target are only needed when a drag starts.
        if (EditorState.playing)
            return
        editorState = EditorState.preview.maskingFrame()
        target = EditorState.masking.maskTarget()
    }

    // The box between the press and the pointer, in clip-frame pixels. Shift makes it a square in
    // canvas pixels; Alt takes the press point as its centre.
    function boxFrom(x0, y0, x1, y1, modifiers) {
        let dx = x1 - x0
        let dy = y1 - y0
        if (modifiers & Qt.ShiftModifier) {
            const side = Math.max(Math.abs(dx) / root.sx, Math.abs(dy) / root.sy)
            dx = (dx < 0 ? -side : side) * root.sx
            dy = (dy < 0 ? -side : side) * root.sy
        }
        if (modifiers & Qt.AltModifier) {
            return Qt.rect(x0 - Math.abs(dx), y0 - Math.abs(dy),
                           2 * Math.abs(dx), 2 * Math.abs(dy))
        }
        return Qt.rect(Math.min(x0, x0 + dx), Math.min(y0, y0 + dy), Math.abs(dx), Math.abs(dy))
    }

    onVisibleChanged: if (visible) refresh()
    Component.onCompleted: refresh()
    Component.onDestruction: ShellBridge.pendingPolygonPoints = 0

    Connections {
        target: EditorState
        function onTracksChanged() { root.refresh() }
        function onClipPropertiesPreviewed(trackIndex, clipIndex, keys) {
            for (const k of keys) {
                if (k.startsWith("mask.") || k === "positionX" || k === "positionY" || k === "scaleX"
                        || k === "scaleY" || k === "rotation" || k === "rotationX"
                        || k === "rotationY" || k === "z" || k === "perspective") {
                    root.refresh()
                    return
                }
            }
        }
        function onSelectionChanged() { root.refresh() }
        function onSelectedClipDataChanged() { root.refresh() }
        // A scrub moves the playhead per scroll event; catch up once when it ends.
        function onPlayheadSecondsChanged() {
            if (!EditorState.scrubbing)
                root.refresh()
        }
        function onScrubbingChanged() {
            if (!EditorState.scrubbing)
                root.refresh()
        }
        function onPlayingChanged() {
            if (!EditorState.playing)
                root.refresh()
        }
    }

    // The clip's destination rect on the canvas, rotated with it, as MaskOverlay places it.
    Item {
        id: clipFrame
        visible: root.hasFrame
        x: (root.editorState.x || 0) * root.sx
        y: (root.editorState.y || 0) * root.sy
        width: Math.max(1, (root.editorState.width || root.canvasW) * root.sx)
        height: Math.max(1, (root.editorState.height || root.canvasH) * root.sy)
        transformOrigin: Item.Center
        // A tilted clip frame goes through the clip's perspective instead of the flat spin.
        readonly property bool is3d: (root.editorState.rotationX || 0) !== 0
                                     || (root.editorState.rotationY || 0) !== 0
                                     || (root.editorState.z || 0) !== 0
                                     || root.editorState.hasAnchorX || root.editorState.hasAnchorY
        // Moved by a transform layer: composed through that parent as well, flat or not.
        readonly property bool hasParent: root.editorState.parentActive === true
        rotation: is3d || hasParent ? 0 : (root.editorState.rotation || 0)
        transform: Matrix4x4 {
            matrix: {
                if (!(clipFrame.is3d || clipFrame.hasParent))
                    return Qt.matrix4x4()
                // clipPoseMatrix places the clip through the scene camera at the playhead.
                Reactive.dependsOn(EditorState.playheadSeconds)
                Reactive.dependsOn(EditorState.tracksRevision)
                return EditorState.preview.clipPoseMatrix(root.editorState, root.editorState.x || 0,
                                                          root.editorState.y || 0,
                                                          root.editorState.width || root.canvasW,
                                                          root.editorState.height || root.canvasH,
                                                          root.editorState.rotation || 0,
                                                          root.sx, root.sy)
            }
        }

        MaskOverlayClipBounds { }

        Shape {
            anchors.fill: parent
            visible: root.drawing && EditorState.preview.maskingTool === "rect"

            ShapePath {
                strokeColor: Theme.c.maskDrawOverlay.stroke
                strokeWidth: Theme.c.maskDrawOverlay.borderWidth
                strokeStyle: ShapePath.DashLine
                dashPattern: [4, 3]
                fillColor: Qt.alpha(Theme.c.maskDrawOverlay.fill, Theme.c.maskDrawOverlay.fillOpacity)

                PathRectangle {
                    x: root.dragBox.x
                    y: root.dragBox.y
                    width: root.dragBox.width
                    height: root.dragBox.height
                }
            }
        }

        Shape {
            anchors.fill: parent
            visible: root.drawing && EditorState.preview.maskingTool === "ellipse"

            ShapePath {
                strokeColor: Theme.c.maskDrawOverlay.stroke
                strokeWidth: Theme.c.maskDrawOverlay.borderWidth
                strokeStyle: ShapePath.DashLine
                dashPattern: [4, 3]
                fillColor: Qt.alpha(Theme.c.maskDrawOverlay.fill, Theme.c.maskDrawOverlay.fillOpacity)

                PathMove {
                    x: root.dragBox.x + root.dragBox.width
                    y: root.dragBox.y + root.dragBox.height / 2
                }
                PathAngleArc {
                    centerX: root.dragBox.x + root.dragBox.width / 2
                    centerY: root.dragBox.y + root.dragBox.height / 2
                    radiusX: root.dragBox.width / 2
                    radiusY: root.dragBox.height / 2
                    startAngle: 0
                    sweepAngle: 360
                }
            }
        }

    }

    // Nothing to draw on: the tool is up, but no clip is selected, or the selected one is off the playhead.
    // Both draw tools take input on the whole overlay rather than the clip frame, so a mask can be
    // started off the clip. Positions are mapped into clip-frame pixels, the frame mask coordinates
    // are normalized to.
    MouseArea {
        id: boxArea
        anchors.fill: parent
        enabled: root.drawTool && root.target.kind !== "none" && root.hasFrame
        preventStealing: true
        onWheel: (wheel) => { wheel.accepted = false }

        onPressed: (mouse) => {
            root.interacting = true
            root.dragOrigin = clipFrame.mapFromItem(boxArea, mouse.x, mouse.y)
        }
        onPositionChanged: (mouse) => {
            if (!root.interacting)
                return
            const p = clipFrame.mapFromItem(boxArea, mouse.x, mouse.y)
            root.drawing = true
            root.dragBox = root.boxFrom(root.dragOrigin.x, root.dragOrigin.y,
                                        p.x, p.y, mouse.modifiers)
        }
        onReleased: (mouse) => {
            if (!root.interacting)
                return
            const p = clipFrame.mapFromItem(boxArea, mouse.x, mouse.y)
            const box = root.boxFrom(root.dragOrigin.x, root.dragOrigin.y,
                                     p.x, p.y, mouse.modifiers)
            root.interacting = false
            root.drawing = false
            // Smaller than this is a stray click, not a mask.
            if (box.width < 4 || box.height < 4)
                return
            const t = EditorState.masking.maskTarget()
            if (t.kind === "none")
                return
            const fw = Math.max(1, clipFrame.width)
            const fh = Math.max(1, clipFrame.height)
            EditorState.masking.addShapeMask(t.track, t.clip,
                                             EditorState.preview.maskingTool === "rect"
                                                 ? "rectangle" : "ellipse",
                                             (box.x + box.width / 2) / fw,
                                             (box.y + box.height / 2) / fh,
                                             box.width / fw, box.height / fh)
            EditorState.preview.maskingTool = ""
        }
        onCanceled: {
            root.interacting = false
            root.drawing = false
        }
    }

    ToolCursor {
        target: boxArea
        shape: EditorState.preview.maskingTool === "ellipse" ? "ellipse" : "rect"
    }

    // The polygon tool: PathEditor's pen on a draft outline, in the selection's clip frame.
    readonly property var touchBarItem: polyEditor.touchBarItem
    readonly property real belowExtent: polyEditor.visible ? polyEditor.belowExtent
                                        : (Theme.touchInput && drawHint.wanted ? drawHint.height + Theme.spacingSm : 0)

    PathEditor {
        id: polyEditor
        anchors.fill: parent
        touchBarBelow: Theme.touchInput
        z: 50
        visible: root.polyActive && root.hasFrame
        backend: "draft"
        draftTarget: "mask"
        frameData: root.editorState
        onExited: EditorState.preview.maskingTool = ""
    }

    Rectangle {
        visible: root.target.kind === "none" || !root.editorState.inside
        anchors.centerIn: parent
        width: hintText.width + Theme.spacingLg * 2
        height: hintText.height + Theme.spacingMd * 2
        radius: Theme.c.maskDrawOverlay.radius
        color: Theme.c.maskDrawOverlay.hintBackground

        Text {
            id: hintText
            anchors.centerIn: parent
            text: root.target.kind === "none"
                  ? qsTr("Select a clip on the timeline to draw a mask")
                  : qsTr("Move the playhead over the selected clip")
            color: Theme.c.maskDrawOverlay.hintForeground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }
    }

    Rectangle {
        id: drawHint
        readonly property bool replaces: root.target.kind === "adjustment"
                                         && EditorState.masking.maskStack(root.target.track, root.target.clip).length > 0
        // Held through a drag on touch so the canvas, which leaves room for it below, does not resize.
        readonly property bool wanted: root.drawTool && root.target.kind !== "none" && root.editorState.inside
        visible: wanted && !root.drawing
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: Theme.touchInput ? undefined : parent.bottom
        anchors.bottomMargin: Theme.spacingLg
        y: Theme.touchInput ? parent.height + Theme.spacingSm : 0
        width: drawHintText.width + Theme.spacingLg * 2
        height: drawHintText.height + Theme.spacingMd * 2
        radius: Theme.c.maskDrawOverlay.radius
        color: Theme.c.maskDrawOverlay.hintBackground

        Text {
            id: drawHintText
            anchors.centerIn: parent
            text: parent.replaces ? qsTr("Drawing replaces this layer's mask")
                                  : Theme.touchInput ? qsTr("Drag on the picture to draw")
                                                     : qsTr("Drag to draw · Shift for square/circle · Alt from centre")
            color: Theme.c.maskDrawOverlay.hintForeground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }
    }
}
