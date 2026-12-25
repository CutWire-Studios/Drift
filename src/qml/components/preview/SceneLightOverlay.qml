import QtQuick
import Drift

// The scene's lights in the 3D view: a symbol where each one stands and, for the selected light,
// the way it shines and a handle on its target. A symbol takes no pointer, since the view's tap picks
// it (PreviewController.pickLight) and the gizmo sits on the selected one.
Item {
    id: root

    readonly property real sx: width / Math.max(1, EditorState.projectFile.projectWidth)
    readonly property real sy: height / Math.max(1, EditorState.projectFile.projectHeight)

    property list<sceneLightMarker> lights
    readonly property int selectedIndex: lights.findIndex(l => l.selected)
    readonly property bool hasTarget: selectedIndex >= 0 && lights[selectedIndex].hasTarget

    function refreshOverlay() {
        if (visible && !EditorState.playing)
            lights = EditorState.preview.lightMarkers(sx)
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
        function onLightWarningsChanged() { root.refreshOverlay() }
    }
    Connections {
        target: EditorState.preview
        function onViewChanged() { root.refreshOverlay() }
    }

    Repeater {
        model: root.lights
        delegate: Item {
            id: marker
            required property sceneLightMarker modelData

            Repeater {
                model: marker.modelData.lines
                delegate: TransformGizmoStroke {
                    ink: marker.modelData.color
                    thickness: Theme.c.transformGizmoHandle.strokeWidth
                    fade: Theme.c.transformGizmoHandle.opacity
                }
            }

            Rectangle {
                width: 22
                height: 22
                radius: width / 2
                x: marker.modelData.position.x - width / 2
                y: marker.modelData.position.y - height / 2
                color: marker.modelData.color
                border.width: Theme.c.depthLight3dKnob.borderWidth
                border.color: marker.modelData.selected ? Theme.c.depthLight3dKnob.borderHover
                                                        : Theme.c.depthLight3dKnob.border

                IconGlyph {
                    anchors.centerIn: parent
                    glyph: marker.modelData.warning ? Theme.icons.warning : Theme.icons.sun
                    iconSize: 13
                    iconColor: Theme.c.depthLight3dKnob.foreground
                }
            }
        }
    }

    // Outside the repeater, so a refresh while it is dragged does not take it away.
    Rectangle {
        visible: root.hasTarget
        width: 14
        height: 14
        radius: Theme.c.depthLight3dAimRing.radius
        x: root.hasTarget ? root.lights[root.selectedIndex].target.x - width / 2 : 0
        y: root.hasTarget ? root.lights[root.selectedIndex].target.y - height / 2 : 0
        color: "transparent"
        border.width: Theme.c.depthLight3dAimRing.borderWidth
        border.color: targetArea.containsMouse || targetArea.pressed
                      ? Theme.c.depthLight3dAimRing.borderHover : Theme.c.depthLight3dAimRing.border

        MouseArea {
            id: targetArea
            anchors.fill: parent
            anchors.margins: -(Theme.touchInput ? Theme.spacingLg : Theme.spacingSm)
            hoverEnabled: true
            cursorShape: Qt.CrossCursor
            preventStealing: true

            // Pointer to ring centre at the press, so the ring does not jump under the pointer.
            property point grab: Qt.point(0, 0)

            onPressed: (mouse) => {
                const p = targetArea.mapToItem(root, mouse.x, mouse.y)
                const at = root.lights[root.selectedIndex].target
                grab = Qt.point(at.x - p.x, at.y - p.y)
                EditorState.beginPreviewDrag(qsTr("Aim light"))
            }
            onPositionChanged: (mouse) => {
                if (!pressed)
                    return
                const p = targetArea.mapToItem(root, mouse.x, mouse.y)
                EditorState.preview.moveLightTarget(EditorState.selectedTrack, EditorState.selectedClip,
                                                    (p.x + grab.x) / root.sx, (p.y + grab.y) / root.sy)
            }
            onReleased: EditorState.commitPreviewDrag()
            onCanceled: EditorState.commitPreviewDrag()
        }
    }
}
