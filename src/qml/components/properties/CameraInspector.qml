import QtQuick
import QtQuick.Controls.Basic
import Drift
// The scene camera: one viewpoint the whole sequence is seen through. A camera clip has no pixels
// of its own, so this is its entire inspector.
//
// Its pose is not stored apart either — position (the eye, world px), rotation, point of
// interest and zoom are the clip's ordinary tracks read with camera meanings (see
// engine/render3d/scene/SceneCamera3d.h), which is what gives the camera keyframes, the keyframe
// graph, easing and undo with no new machinery. The property keys below are therefore the familiar
// ones: x/y/z, rotationX/rotationY/rotation, anchorX/Y/Z and perspective (the zoom).
// Only the lens (depth of field and fog) is the camera's own: Clip::lens, whose four numbers are
// keyframe props too (focusDistance, fStop, fogStart, fogDensity).
Item {
    id: root

    property int clipDataRevision: 0
    readonly property clipView clipData: {
        Reactive.dependsOn(clipDataRevision)
        return EditorState.selectedClipData
    }
    readonly property bool hasSelection: clipData.id !== ""
    readonly property bool isCamera: hasSelection && clipData.kind === "adjustment"
                                     && clipData.adjustmentKind === "camera"

    readonly property int canvasW: {
        return Math.max(1, EditorState.projectFile.projectWidth)
    }
    readonly property int canvasH: {
        return Math.max(1, EditorState.projectFile.projectHeight)
    }
    readonly property real defaultZoom: canvasH * 0.5 / 0.24
    readonly property bool aiming: hasSelection && clipData.aimAtTarget

    readonly property var propPosX: { "key": "positionX", "label": qsTr("Position X"), "def": root.canvasW / 2, "decimals": 0 }
    readonly property var propPosY: { "key": "positionY", "label": qsTr("Position Y"), "def": root.canvasH / 2, "decimals": 0 }
    readonly property var propPosZ: { "key": "z", "label": qsTr("Position Z"), "def": -root.defaultZoom, "decimals": 0 }
    readonly property var propRotX: { "key": "rotationX", "label": qsTr("Rotation X"), "def": 0.0, "decimals": 1 }
    readonly property var propRotY: { "key": "rotationY", "label": qsTr("Rotation Y"), "def": 0.0, "decimals": 1 }
    readonly property var propRotZ: { "key": "rotation", "label": qsTr("Rotation Z"), "def": 0.0, "decimals": 1 }
    readonly property var propPoiX: { "key": "anchorX", "label": qsTr("Point of Interest X"), "def": root.canvasW / 2, "decimals": 0 }
    readonly property var propPoiY: { "key": "anchorY", "label": qsTr("Point of Interest Y"), "def": root.canvasH / 2, "decimals": 0 }
    readonly property var propPoiZ: { "key": "anchorZ", "label": qsTr("Point of Interest Z"), "def": 0.0, "decimals": 0 }
    readonly property var propZoom: { "key": "perspective", "label": qsTr("Zoom"), "def": root.defaultZoom, "decimals": 0 }

    // The zoom at the playhead, which the focal length and field of view fields show in their units.
    readonly property real zoomNow: {
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(EditorState.tracksRevision)
        if (!isCamera)
            return root.defaultZoom
        return EditorState.propertyValueAt(EditorState.selectedTrack, EditorState.selectedClip,
                                           "perspective", EditorState.inspectorPlayheadSeconds,
                                           root.defaultZoom)
    }

    readonly property clipLensView lens: clipData.lens
    readonly property string sharpRange: {
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(EditorState.tracksRevision)
        if (!isCamera || !lens.depthOfField)
            return ""
        return EditorState.cameraSharpRangeText(EditorState.selectedTrack, EditorState.selectedClip,
                                                EditorState.inspectorPlayheadSeconds)
    }

    component LensRow: PropertyKeyframeRow {
        id: lensRow
        property string key
        property string label
        property real def: 0
        property int decimals: 0
        width: parent ? parent.width : 0
        propDef: ({ "key": lensRow.key, "label": lensRow.label, "def": lensRow.def, "decimals": lensRow.decimals })
        useSlider: true
    }

    function setZoom(zoom) {
        EditorState.showKeyframeGraphProperty("perspective")
        EditorState.setClipPropertyValue(EditorState.selectedTrack, EditorState.selectedClip, "perspective",
                                         EditorState.playheadSeconds, zoom)
    }

    implicitHeight: column.implicitHeight

    Column {
        id: column
        width: parent.width
        spacing: Theme.spacingMd

        Text {
            width: parent.width
            visible: !root.isCamera
            text: qsTr("Select a camera clip to frame the shot.")
            color: Theme.c.cameraInspector.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
            wrapMode: Text.WordWrap
        }

        Column {
            width: parent.width
            visible: root.isCamera
            spacing: Theme.spacingMd

            Text {
                width: parent.width
                text: qsTr("Everything on the timeline is seen through this camera while the clip "
                           + "lasts. Position is the camera's eye in the same 3D space as the clips; "
                           + "a camera at rest looks exactly like no camera at all.")
                SearchAnchor {
                    searchId: "camera-position"
                    title: qsTr("Camera position")
                    keywords: "3d eye"
                }
                color: Theme.c.cameraInspector.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
                wrapMode: Text.WordWrap
            }

            PropertyKeyframeRow {
                width: parent.width
                propDef: root.propPosX
                keyframeList: root.clipData.keyframes.positionX.points
                useSlider: true
                sliderFrom: -root.canvasW * 2
                sliderTo: root.canvasW * 3
                unit: "px"
            }
            PropertyKeyframeRow {
                width: parent.width
                propDef: root.propPosY
                keyframeList: root.clipData.keyframes.positionY.points
                useSlider: true
                sliderFrom: -root.canvasH * 2
                sliderTo: root.canvasH * 3
                unit: "px"
            }
            PropertyKeyframeRow {
                width: parent.width
                propDef: root.propPosZ
                keyframeList: root.clipData.keyframes.z.points
                useSlider: true
                sliderFrom: -8000
                sliderTo: 4000
                unit: "px"
            }

            // Turns the camera about its own eye, yaw first, so the horizon stays level at zero roll.
            SearchAnchor {
                searchId: "camera-rotation"
                title: qsTr("Camera rotation")
                keywords: "3d pitch yaw roll orientation"
                target: cameraRotationXRow
            }
            PropertyKeyframeRow {
                id: cameraRotationXRow
                width: parent.width
                propDef: root.propRotX
                keyframeList: root.clipData.keyframes.rotationX.points
                useSlider: true
                sliderFrom: -180
                sliderTo: 180
                unit: "°"
            }
            PropertyKeyframeRow {
                width: parent.width
                propDef: root.propRotY
                keyframeList: root.clipData.keyframes.rotationY.points
                useSlider: true
                sliderFrom: -180
                sliderTo: 180
                unit: "°"
            }
            PropertyKeyframeRow {
                width: parent.width
                propDef: root.propRotZ
                keyframeList: root.clipData.keyframes.rotation.points
                useSlider: true
                sliderFrom: -180
                sliderTo: 180
                unit: "°"
            }

            ThemedSwitch {
                text: qsTr("Aim at target")
                tooltip: qsTr("Keep the camera facing its point of interest. Rotation then turns the camera relative to that aim.")
                SearchAnchor {
                    searchId: "camera-aim-at-target"
                    title: qsTr("Aim at target")
                    keywords: "3d point of interest look at two-node"
                }
                Binding on checked {
                    value: {
                        Reactive.dependsOn(root.clipDataRevision)
                        return root.aiming
                    }
                }
                onToggled: EditorState.setCameraAimAtTarget(EditorState.selectedTrack,
                                                            EditorState.selectedClip, checked)
            }
            PropertyKeyframeRow {
                visible: root.aiming
                width: parent.width
                propDef: root.propPoiX
                keyframeList: root.clipData.keyframes.anchorX.points
                useSlider: true
                sliderFrom: -root.canvasW * 2
                sliderTo: root.canvasW * 3
                unit: "px"
            }
            PropertyKeyframeRow {
                visible: root.aiming
                width: parent.width
                propDef: root.propPoiY
                keyframeList: root.clipData.keyframes.anchorY.points
                useSlider: true
                sliderFrom: -root.canvasH * 2
                sliderTo: root.canvasH * 3
                unit: "px"
            }
            PropertyKeyframeRow {
                visible: root.aiming
                width: parent.width
                propDef: root.propPoiZ
                keyframeList: root.clipData.keyframes.anchorZ.points
                useSlider: true
                sliderFrom: -4000
                sliderTo: 4000
                unit: "px"
            }

            SearchAnchor {
                searchId: "camera-zoom"
                title: qsTr("Camera zoom")
                keywords: "3d lens focal length fov field of view"
                target: cameraZoomRow
            }
            PropertyKeyframeRow {
                id: cameraZoomRow
                width: parent.width
                propDef: root.propZoom
                keyframeList: root.clipData.keyframes.perspective.points
                useSlider: true
                sliderFrom: 200
                sliderTo: 8000
                unit: "px"
            }
            Row {
                width: parent.width
                spacing: Theme.spacingMd

                Column {
                    width: (parent.width - parent.spacing) / 2
                    spacing: 4
                    Text {
                        text: qsTr("Focal length")
                        color: Theme.c.cameraInspector.foregroundMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeXs
                    }
                    ThemedNumberField {
                        id: focalField
                        width: parent.width
                        from: 1
                        to: 2000
                        decimals: 1
                        step: 1
                        unit: "mm"
                        Binding on value {
                            when: !focalField.activeFocus
                            value: root.zoomNow * 24 / root.canvasH
                        }
                        onEdited: v => root.setZoom(EditorState.cameraZoomFromFocalLength(v))
                    }
                }
                Column {
                    width: (parent.width - parent.spacing) / 2
                    spacing: 4
                    Text {
                        text: qsTr("Field of view")
                        color: Theme.c.cameraInspector.foregroundMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeXs
                    }
                    ThemedNumberField {
                        id: fovField
                        width: parent.width
                        from: 1
                        to: 170
                        decimals: 1
                        step: 1
                        unit: "°"
                        Binding on value {
                            when: !fovField.activeFocus
                            value: 2 * Math.atan(root.canvasH * 0.5 / Math.max(1, root.zoomNow)) * 180 / Math.PI
                        }
                        onEdited: v => root.setZoom(EditorState.cameraZoomFromFov(v))
                    }
                }
            }

            Text {
                width: parent.width
                text: qsTr("Zoom, focal length (36 × 24 mm film) and field of view are one setting in "
                           + "three units. Zooming does not move the camera. While this camera is "
                           + "running it replaces each clip's own Perspective value, because a scene "
                           + "has one viewer.")
                color: Theme.c.cameraInspector.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
                wrapMode: Text.WordWrap
            }

            Row {
                spacing: Theme.spacingSm

                ThemedButton {
                    id: addMoveButton
                    text: qsTr("Add camera move")
                    tooltip: qsTr("Keys a named move (dolly, pan, crane, orbit…) over the work area, else this clip, from the camera's current framing.")
                    onClicked: moveMenu.popup(0, addMoveButton.height + 2)
                }

                ThemedButton {
                    text: qsTr("Reset camera")
                    tooltip: qsTr("Back to rest: the default position, no rotation, no target and the default zoom, framing the canvas head on.")
                    onClicked: EditorState.preview.resetSceneCamera(EditorState.selectedTrack, EditorState.selectedClip)
                }
            }

            SearchAnchor {
                searchId: "camera-depth-of-field"
                title: qsTr("Depth of field")
                keywords: "3d camera blur bokeh focus lens"
                target: dofHeader
            }
            CollapsibleSectionHeader {
                id: dofHeader
                objectName: "cameraDepthOfField"
                title: qsTr("Depth of field")
                tooltip: qsTr("Blur what is nearer or farther than the focus distance")
                collapsible: false
                showSwitch: true
                switchChecked: root.lens.depthOfField
                switchTooltip: qsTr("Blur what is nearer or farther than the focus distance")
                onSwitchToggled: on => EditorState.setCameraDepthOfField(EditorState.selectedTrack,
                                                                         EditorState.selectedClip, on)
            }
            Column {
                width: parent.width
                visible: root.lens.depthOfField
                spacing: Theme.spacingMd

                SearchAnchor {
                    searchId: "camera-focus-distance"
                    title: qsTr("Focus distance")
                    keywords: "3d camera depth of field sharp focus plane"
                    target: focusRow
                }
                LensRow {
                    id: focusRow
                    key: "focusDistance"
                    label: qsTr("Focus distance")
                    def: root.zoomNow
                    keyframeList: root.lens.focusDistance.points
                    sliderFrom: 1
                    sliderTo: 8000
                    unit: "px"
                }
                ThemedButton {
                    id: focusButton
                    text: qsTr("Focus on clip")
                    tooltip: qsTr("Set the focus distance to a clip's distance from the camera at the playhead")
                    onClicked: {
                        focusMenu.targets = EditorState.lightAimTargets()
                        focusMenu.popup(focusButton, 0, focusButton.height + 2)
                    }
                }
                SearchAnchor {
                    searchId: "camera-f-stop"
                    title: qsTr("Aperture / f-stop")
                    keywords: "3d camera depth of field blur amount iris"
                    target: fStopRow
                }
                LensRow {
                    id: fStopRow
                    key: "fStop"
                    label: qsTr("F-stop")
                    def: 2.8
                    decimals: 1
                    keyframeList: root.lens.fStop.points
                    sliderFrom: 0.5
                    sliderTo: 22
                }
                ThemedLabel {
                    objectName: "cameraSharpRange"
                    width: parent.width
                    text: root.sharpRange
                }
            }

            SearchAnchor {
                searchId: "camera-fog"
                title: qsTr("Fog")
                keywords: "3d camera mist haze distance depth atmosphere"
                target: fogHeader
            }
            CollapsibleSectionHeader {
                id: fogHeader
                objectName: "cameraFog"
                title: qsTr("Fog")
                tooltip: qsTr("Fade what is far from the camera into a colour")
                collapsible: false
                showSwitch: true
                switchChecked: root.lens.fog
                switchTooltip: qsTr("Fade what is far from the camera into a colour")
                onSwitchToggled: on => EditorState.setCameraFog(EditorState.selectedTrack, EditorState.selectedClip, on)
            }
            Column {
                width: parent.width
                visible: root.lens.fog
                spacing: Theme.spacingMd

                Column {
                    width: parent.width
                    spacing: Theme.spacingXs

                    ThemedLabel {
                        text: qsTr("Colour")
                    }
                    ColorSwatchField {
                        hex: root.isCamera ? root.lens.fogColor : "#c8d2de"
                        tooltip: qsTr("Choose fog colour")
                        livePreview: true
                        onPreviewed: value => EditorState.previewSetCameraFogColor(EditorState.selectedTrack,
                                                                                   EditorState.selectedClip, value)
                        onEdited: value => EditorState.setCameraFogColor(EditorState.selectedTrack,
                                                                         EditorState.selectedClip, value)
                    }
                }
                LensRow {
                    key: "fogStart"
                    label: qsTr("Starts at")
                    def: root.zoomNow
                    keyframeList: root.lens.fogStart.points
                    sliderFrom: 0
                    sliderTo: 8000
                    unit: "px"
                }
                LensRow {
                    key: "fogDensity"
                    label: qsTr("Density")
                    def: 1
                    decimals: 2
                    keyframeList: root.lens.fogDensity.points
                    sliderFrom: 0
                    sliderTo: 10
                }
            }

            ThemedContextMenu {
                id: focusMenu
                property list<lightAimTarget> targets

                Instantiator {
                    model: focusMenu.targets
                    delegate: ThemedMenuItem {
                        required property lightAimTarget modelData
                        text: modelData.name
                        onTriggered: EditorState.focusCameraOn(EditorState.selectedTrack, EditorState.selectedClip,
                                                               modelData.track, modelData.clip)
                    }
                    onObjectAdded: (i, object) => focusMenu.insertItem(i, object)
                    onObjectRemoved: (i, object) => focusMenu.removeItem(object)
                }
            }

            ThemedContextMenu {
                id: moveMenu

                Instantiator {
                    model: EditorState.cameraMovePresets()
                    delegate: ThemedMenuItem {
                        required property cameraMovePreset modelData
                        text: modelData.label
                        onTriggered: EditorState.addCameraMove(modelData.id)
                    }
                    onObjectAdded: (i, object) => moveMenu.insertItem(i, object)
                    onObjectRemoved: (i, object) => moveMenu.removeItem(object)
                }
            }
        }
    }
}
