import QtQuick
import QtQuick.Effects
import Drift

// Click-to-pick object cutout on the target clip's frame. The prompt points and the live matte
// come from EditorState.segmentation, which encodes the frame under the playhead; propagation
// runs from the Masking panel.
//
// A click adds an include point or, in Exclude mode, an exclude point. The mode is the Include / Exclude
// chips (EditorState.masking.brushErase, the brush's own state), X swaps them, and Alt, Ctrl or the right
// button exclude for one click. Clicking an existing point removes it.
ManipOverlay {
    id: root

    // Sizing and the finger-oriented chrome; each press's own device still decides the behaviour.
    property bool touch: Theme.touchInput

    refreshPolicy: "settled"
    previewKeys: ["positionX", "positionY", "scaleX", "scaleY", "rotation", "rotationX", "rotationY", "z",
                  "perspective"]
    refreshOnClipData: true
    onRefreshRequested: refresh()
    touchBar: touch ? touchBarComponent : null

    // Snapshot from PreviewController::maskingFrame(): the selection's frame, and whether it is under the
    // playhead. Nothing is placed or accepted while it is not.
    property previewBox editorState
    readonly property bool hasFrame: !!editorState.hasFrame
    // The selection's mask target (MaskingController::maskTarget). Assigned, not bound, so it
    // refreshes on the same signals as editorState.
    property maskTargetView target: ({ kind: "none" })
    readonly property bool aiActive: target.kind === "clip"

    // The clip the segmentation session is open on, empty when none. Kept here so that closing or
    // retargeting always ends the session that was actually begun. By id: inserted tracks shift indices.
    property string sessionClipId: ""

    property int hoverIndex: -1
    hint: !aiActive || !editorState.inside || EditorState.segmentation.running ? ""
          : EditorState.segmentation.backendUsesPoints
            ? (EditorState.segmentation.sessionPoints.length === 0
               ? (touch ? qsTr("Tap the object to select it. Switch to Exclude to mark what to leave out.")
                        : qsTr("Click the object to select it. Right-click, Alt-click or X to exclude."))
               : qsTr("Add points to refine, then press “Cut out through whole clip” in the Masking panel"))
            : (EditorState.segmentation.backends().length === 0
               ? qsTr("Install a cutout model in the Masking panel first")
               : qsTr("People are found automatically. Press “Cut out people” in the Masking panel"))

    readonly property real canvasW: Math.max(1, editorState.canvasWidth || 1)
    readonly property real canvasH: Math.max(1, editorState.canvasHeight || 1)
    readonly property real sx: root.width / canvasW
    readonly property real sy: root.height / canvasH

    function refresh() {
        // Hidden: onVisibleChanged catches up when shown.
        if (!visible)
            return
        // Playhead ticks ~60 Hz; the frame and target are only needed when a click lands.
        if (EditorState.playing)
            return
        editorState = EditorState.preview.maskingFrame()
        target = EditorState.masking.maskTarget()
        syncSession()
    }

    function syncSession() {
        const wantId = visible && aiActive ? EditorState.masking.clipIdAt(target.track, target.clip) : ""
        if (wantId === sessionClipId)
            return
        if (sessionClipId !== "")
            EditorState.segmentation.endSession()
        sessionClipId = wantId
        if (sessionClipId !== "")
            EditorState.segmentation.beginSessionAtPlayhead(target.track, target.clip)
    }

    // Scrubbing and playback each pay a multi-second encode per frame, so the session only follows
    // the playhead once it has rested for a moment.
    function scheduleFrame() {
        if (!EditorState.playing && !EditorState.scrubbing)
            frameTimer.restart()
    }

    function pointAt(x, y) {
        return EditorState.segmentation.pointIndexAt(x / Math.max(1, clipFrame.width), y / Math.max(1, clipFrame.height),
                                                    8, clipFrame.width, clipFrame.height)
    }

    onVisibleChanged: {
        if (visible)
            refresh()
        syncSession()
    }
    Component.onCompleted: refresh()
    Component.onDestruction: {
        if (sessionClipId !== "")
            EditorState.segmentation.endSession()
        sessionClipId = ""
    }

    Timer {
        id: frameTimer
        interval: 250
        repeat: false
        onTriggered: {
            if (root.sessionClipId !== "" && !EditorState.playing && !EditorState.scrubbing)
                EditorState.segmentation.setFrameSeconds(EditorState.playheadSeconds)
        }
    }

    Connections {
        target: EditorState
        function onPlayheadSecondsChanged() { root.scheduleFrame() }
        function onScrubbingChanged() { root.scheduleFrame() }
        function onPlayingChanged() {
            if (!EditorState.playing)
                root.scheduleFrame()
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

        // The "maskAlpha" variant carries the coverage in alpha over white, so colorizing it tints
        // only the object and leaves the rest of the frame untouched.
        Image {
            id: liveMask
            anchors.fill: parent
            source: EditorState.segmentation.previewMaskUrl.replace("/mask?", "/maskAlpha?")
            cache: false
            fillMode: Image.Stretch
            visible: false
            layer.enabled: true
        }

        MultiEffect {
            anchors.fill: parent
            source: liveMask
            visible: root.aiActive && EditorState.segmentation.previewMaskUrl !== ""
            colorization: 1.0
            colorizationColor: Theme.c.maskAiOverlay.tint
            opacity: Theme.c.maskAiOverlay.tintOpacity
        }

        // Clicks on the frame: left adds a point in the chips' mode; right, Ctrl or Alt exclude for that
        // click. A click within 8 px of an existing point removes that point instead.
        ToolCursor {
            target: pointArea
            shape: EditorState.segmentation.previewBusy ? "busy" : (pointArea.excludeNow ? "aiExclude" : "aiInclude")
        }

        MouseArea {
            id: pointArea
            anchors.fill: parent
            enabled: root.aiActive && !EditorState.segmentation.running && EditorState.segmentation.backendUsesPoints
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton

            property bool excludeHeld: false
            readonly property bool excludeNow: excludeHeld || EditorState.masking.brushErase
            onWheel: (wheel) => { wheel.accepted = false }

            onPositionChanged: (mouse) => {
                excludeHeld = (mouse.modifiers & (Qt.ControlModifier | Qt.AltModifier)) !== 0
                root.hoverIndex = root.pointAt(mouse.x, mouse.y)
            }
            onExited: root.hoverIndex = -1
            onClicked: (mouse) => {
                const hit = root.pointAt(mouse.x, mouse.y)
                if (hit >= 0) {
                    EditorState.segmentation.removePoint(hit)
                    root.hoverIndex = -1
                    return
                }
                const exclude = mouse.button === Qt.RightButton
                                || (mouse.modifiers & (Qt.ControlModifier | Qt.AltModifier)) !== 0
                                || EditorState.masking.brushErase
                EditorState.segmentation.addPoint(mouse.x / Math.max(1, clipFrame.width),
                                                  mouse.y / Math.max(1, clipFrame.height),
                                                  !exclude)
            }
        }

        Repeater {
            model: EditorState.segmentation.sessionPoints

            delegate: Rectangle {
                id: pointDot
                required property segmentPoint modelData
                required property int index

                width: 12
                height: 12
                radius: Theme.radiusPill
                x: modelData.x * clipFrame.width - width / 2
                y: modelData.y * clipFrame.height - height / 2
                scale: index === root.hoverIndex ? 1.35 : 1
                color: modelData.include ? Theme.c.maskAiOverlay.include : Theme.c.maskAiOverlay.exclude
                border.width: Theme.c.maskDrawOverlay.borderWidth
                border.color: Theme.c.maskAiOverlay.pointBorder

                Text {
                    anchors.centerIn: parent
                    text: pointDot.modelData.include ? "+" : "−"
                    color: Theme.c.maskAiOverlay.pointBorder
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeXs
                    font.bold: true
                }
            }
        }

        // Status over the frame while a frame encodes, a mask infers, or the clip is tracked.
        Rectangle {
            id: busyBadge
            visible: root.aiActive && (EditorState.segmentation.running || EditorState.segmentation.previewBusy)
            x: Theme.spacingSm
            y: Theme.spacingSm
            width: busyRow.width + Theme.spacingMd * 2
            height: busyRow.height + Theme.spacingSm * 2
            radius: Theme.c.maskDrawOverlay.radius
            color: Theme.c.maskAiOverlay.badgeBackground

            Row {
                id: busyRow
                anchors.centerIn: parent
                spacing: Theme.spacingSm

                IconGlyph {
                    glyph: Theme.icons.spinner
                    iconSize: Theme.iconSizeSm
                    iconColor: Theme.c.maskAiOverlay.badgeForeground

                    RotationAnimator on rotation {
                        running: busyBadge.visible
                        loops: Animation.Infinite
                        from: 0
                        to: 360
                        duration: 900
                    }
                }

                Text {
                    text: EditorState.segmentation.running
                          ? qsTr("Tracking object… %1%").arg(Math.round(EditorState.segmentation.progress * 100))
                          : qsTr("Analyzing frame…")
                    color: Theme.c.maskAiOverlay.badgeForeground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeXs
                }
            }
        }
    }

    // Nothing to pick on: the tool is up, but the selection is not a clip, or it is off the playhead.
    Rectangle {
        visible: root.target.kind !== "clip" || !root.editorState.inside
        anchors.centerIn: parent
        width: noClipText.width + Theme.spacingLg * 2
        height: noClipText.height + Theme.spacingMd * 2
        radius: Theme.c.maskDrawOverlay.radius
        color: Theme.c.maskDrawOverlay.hintBackground

        Text {
            id: noClipText
            anchors.centerIn: parent
            text: root.target.kind !== "clip"
                  ? qsTr("Select a clip on the timeline to pick an object")
                  : qsTr("Move the playhead over the selected clip")
            color: Theme.c.maskDrawOverlay.hintForeground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }
    }

    Rectangle {
        visible: !root.touch && root.aiActive && root.editorState.inside && !EditorState.segmentation.running
                 && EditorState.segmentation.backendUsesPoints
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.spacingLg
        width: modeRow.implicitWidth + Theme.spacingMd * 2
        height: modeRow.implicitHeight + Theme.spacingSm * 2
        radius: Theme.c.manipContextBar.radius
        color: Theme.c.manipContextBar.background
        border.width: Theme.c.manipContextBar.borderWidth
        border.color: Theme.c.manipContextBar.border
        z: 95

        MouseArea {
            anchors.fill: parent
        }

        MaskModeChips {
            id: modeRow
            anchors.centerIn: parent
        }
    }

    Component {
        id: touchBarComponent

        TouchContextBar {
            visible: root.aiActive && root.editorState.inside && EditorState.segmentation.backendUsesPoints
            chips: []

            MaskModeChips {
                touch: true
            }
        }
    }
}
