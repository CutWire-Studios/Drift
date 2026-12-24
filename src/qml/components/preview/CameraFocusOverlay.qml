import QtQuick
import Drift

// The selected camera's focus plane in the 3D view while its depth of field is on: the frame at the
// focus distance and a handle on the view axis that drags it nearer or farther
// (PreviewController.cameraFocusPlane, dragCameraFocus).
Item {
    id: root

    readonly property real sx: width / Math.max(1, EditorState.projectFile.projectWidth)
    readonly property real sy: height / Math.max(1, EditorState.projectFile.projectHeight)

    property cameraFocusPlane plane

    function refreshOverlay() {
        if (visible && !EditorState.playing)
            plane = EditorState.preview.cameraFocusPlane(sx)
    }

    onVisibleChanged: refreshOverlay()
    onSxChanged: refreshOverlay()
    Component.onCompleted: refreshOverlay()

    Connections {
        target: EditorState
        function onTracksChanged() { root.refreshOverlay() }
        function onClipPropertiesPreviewed(trackIndex, clipIndex, keys) { root.refreshOverlay() }
        function onSelectionChanged() { root.refreshOverlay() }
        function onPlayheadSecondsChanged() { root.refreshOverlay() }
        function onPlayingChanged() { root.refreshOverlay() }
    }
    Connections {
        target: EditorState.preview
        function onViewChanged() { root.refreshOverlay() }
    }

    Repeater {
        model: root.plane.lines
        delegate: TransformGizmoStroke {
            ink: Theme.c.cameraFocusPlane.stroke
            thickness: Theme.c.cameraFocusPlane.strokeWidth
            fade: Theme.c.cameraFocusPlane.strokeOpacity
        }
    }

    // Outside the repeater, so a refresh while it is dragged does not take it away.
    Rectangle {
        visible: root.plane.valid && root.plane.hasHandle
        width: Theme.c.cameraFocusPlane.handleSize
        height: width
        radius: width / 2
        x: root.plane.handle.x - width / 2
        y: root.plane.handle.y - height / 2
        color: Theme.c.cameraFocusPlane.handle
        border.width: Theme.c.cameraFocusPlane.handleBorderWidth
        border.color: handleArea.containsMouse || handleArea.pressed ? Theme.c.cameraFocusPlane.handleBorderHover
                                                                     : Theme.c.cameraFocusPlane.handleBorder

        MouseArea {
            id: handleArea
            anchors.fill: parent
            anchors.margins: -(Theme.touchInput ? Theme.spacingLg : Theme.spacingSm)
            hoverEnabled: true
            cursorShape: Qt.SizeVerCursor
            preventStealing: true

            // The plane at the press; every move is measured from there.
            property real startDistance: 0
            property point press: Qt.point(0, 0)
            property int trackIndex: -1
            property int clipIndex: -1

            onPressed: (mouse) => {
                press = handleArea.mapToItem(root, mouse.x, mouse.y)
                startDistance = root.plane.distance
                trackIndex = root.plane.track
                clipIndex = root.plane.clip
                EditorState.drag.begin("focus", mouse.source !== Qt.MouseEventNotSynthesized ? DragSession.Touch
                                                                                             : DragSession.Mouse,
                                       qsTr("Focus distance"))
            }
            onPositionChanged: (mouse) => {
                // Esc ends the session and reverts it; the pointer still down must not write again.
                if (!pressed || !EditorState.drag.interacting || EditorState.drag.kind !== "focus")
                    return
                const p = handleArea.mapToItem(root, mouse.x, mouse.y)
                EditorState.preview.dragCameraFocus(trackIndex, clipIndex, startDistance, press.x / root.sx, press.y / root.sy,
                                                    p.x / root.sx, p.y / root.sy)
            }
            onReleased: finish()
            onCanceled: finish()

            function finish() {
                if (EditorState.drag.interacting && EditorState.drag.kind === "focus")
                    EditorState.drag.commit()
            }
        }
    }
}
