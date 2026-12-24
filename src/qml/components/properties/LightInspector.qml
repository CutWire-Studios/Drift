import QtQuick
import Drift

// A light clip: it has no pixels of its own, so this is its entire inspector. Position, rotation and
// target are the clip's ordinary tracks, read with a light's meanings (engine/render3d/scene/SceneLights.h),
// so the keyframe rows, the graph and undo work on them as on any clip.
Item {
    id: root

    property int clipDataRevision: 0
    readonly property clipView clipData: {
        Reactive.dependsOn(clipDataRevision)
        return EditorState.selectedClipData
    }
    readonly property bool isLight: clipData.id !== "" && clipData.light.type !== ""
    readonly property string type: clipData.light.type
    // A point light shines every way, so it has nothing to aim.
    readonly property bool turns: isLight && type !== "point"
    readonly property bool aiming: turns && clipData.aimAtTarget
    readonly property int canvasW: Math.max(1, EditorState.projectFile.projectWidth)
    readonly property int canvasH: Math.max(1, EditorState.projectFile.projectHeight)

    readonly property list<string> warnings: {
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(EditorState.tracksRevision)
        Reactive.dependsOn(EditorState.inspectorPlayheadSeconds)
        // The renderer's news (a shader that did not compile, a shadow that could not be made).
        Reactive.dependsOn(EditorState.lightWarningsRevision)
        return EditorState.lightWarnings(EditorState.selectedTrack, EditorState.selectedClip)
    }
    readonly property string shadowHint: {
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(EditorState.tracksRevision)
        Reactive.dependsOn(EditorState.inspectorPlayheadSeconds)
        return isLight ? EditorState.lightShadowHint(EditorState.selectedTrack, EditorState.selectedClip) : ""
    }
    // A point light throws no shadow.
    readonly property bool shadowCapable: isLight && type !== "point"
    readonly property bool castsShadow: shadowCapable && clipData.light.castsShadow
    readonly property real shadowArea: isLight ? clipData.light.shadowArea : 0
    readonly property real shadowAreaMax: canvasW * 4
    function shadowAreaText(area: real): string {
        return area < 1 ? qsTr("Auto") : qsTr("%1 px").arg(Math.round(area))
    }
    readonly property int ignoringCount: {
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(EditorState.tracksRevision)
        return EditorState.clipsIgnoringLight(EditorState.selectedTrack, EditorState.selectedClip).length
    }

    component LightRow: PropertyKeyframeRow {
        id: lightRow
        property string key
        property string label
        property real def: 0
        property int decimals: 0
        width: parent ? parent.width : 0
        propDef: ({ "key": lightRow.key, "label": lightRow.label, "def": lightRow.def, "decimals": lightRow.decimals })
        useSlider: true
    }

    implicitHeight: column.implicitHeight

    Column {
        id: column
        width: parent.width
        spacing: Theme.spacingMd

        ThemedLabel {
            width: parent.width
            visible: !root.isLight
            text: qsTr("Select a light clip to aim and colour it.")
        }

        Column {
            width: parent.width
            visible: root.isLight
            spacing: Theme.spacingMd

            Repeater {
                model: root.warnings
                delegate: Row {
                    id: warningRow
                    required property string modelData
                    width: parent.width
                    spacing: Theme.spacingXs
                    IconGlyph {
                        glyph: Theme.icons.warning
                        iconSize: 12
                        iconColor: Theme.c.model3DInspector.iconWarning
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    ThemedLabel {
                        width: parent.width - 12 - parent.spacing
                        text: warningRow.modelData
                    }
                }
            }

            ThemedLabel {
                objectName: "lightShadowHint"
                width: parent.width
                visible: root.shadowHint !== ""
                text: root.shadowHint
            }

            Column {
                objectName: "lightIgnored"
                width: parent.width
                spacing: Theme.spacingSm
                visible: root.ignoringCount > 0

                ThemedLabel {
                    width: parent.width
                    tone: "default"
                    text: qsTr("%n clip(s) ignore scene lights", "", root.ignoringCount)
                }
                ThemedButton {
                    text: qsTr("Light them")
                    tooltip: qsTr("Let every 3D clip under this light take the scene lights")
                    onClicked: EditorState.lightIgnoringClips(EditorState.selectedTrack, EditorState.selectedClip)
                }
            }

            Column {
                width: parent.width
                spacing: Theme.spacingXs

                ThemedLabel {
                    text: qsTr("Type")
                    SearchAnchor {
                        searchId: "light-type"
                        title: qsTr("Light type")
                        keywords: "3d spot directional sun point lamp"
                    }
                }
                ThemedComboBox {
                    readonly property var ids: ["spot", "directional", "point"]
                    width: parent.width
                    model: [qsTr("Spot"), qsTr("Directional"), qsTr("Point")]
                    currentIndex: Math.max(0, ids.indexOf(root.type))
                    tooltip: qsTr("Spot: a cone from where the light stands. Directional: parallel rays, like the sun. Point: every way, like a bulb.")
                    onActivated: EditorState.setLightType(EditorState.selectedTrack, EditorState.selectedClip,
                                                          ids[currentIndex])
                }
            }

            Column {
                width: parent.width
                spacing: Theme.spacingXs

                ThemedLabel {
                    text: qsTr("Colour")
                    SearchAnchor {
                        searchId: "light-color"
                        title: qsTr("Light colour")
                        keywords: "3d color tint"
                    }
                }
                ColorSwatchField {
                    hex: root.isLight ? root.clipData.light.color : "#ffffff"
                    tooltip: qsTr("Choose light colour")
                    livePreview: true
                    onPreviewed: value => EditorState.previewSetLightColor(EditorState.selectedTrack,
                                                                           EditorState.selectedClip, value)
                    onEdited: value => EditorState.setLightColor(EditorState.selectedTrack,
                                                                 EditorState.selectedClip, value)
                }
            }

            SearchAnchor {
                searchId: "light-intensity"
                title: qsTr("Light intensity")
                keywords: "3d brightness strength"
                target: intensityRow
            }
            LightRow {
                id: intensityRow
                key: "lightIntensity"
                label: qsTr("Intensity")
                def: 1
                decimals: 2
                keyframeList: root.clipData.light.intensity.points
                sliderFrom: 0
                sliderTo: 5
            }
            LightRow {
                visible: root.type === "spot"
                key: "lightCone"
                label: qsTr("Cone")
                def: 60
                decimals: 1
                keyframeList: root.clipData.light.cone.points
                sliderFrom: 1
                sliderTo: 170
                unit: "°"
            }
            // Parallel rays do not get weaker on their way.
            LightRow {
                visible: root.type !== "directional"
                key: "lightRange"
                label: qsTr("Range (0 = endless)")
                keyframeList: root.clipData.light.range.points
                sliderFrom: 0
                sliderTo: root.canvasW * 4
                unit: "px"
            }

            ThemedSwitch {
                objectName: "lightCastsShadow"
                visible: root.shadowCapable
                text: qsTr("Casts shadow")
                tooltip: qsTr("Let the clips lit by this light throw shadows onto each other. A device draws them for a limited number of lights.")
                SearchAnchor {
                    searchId: "light-casts-shadow"
                    title: qsTr("Light casts shadow")
                    keywords: "3d shadow cast"
                }
                Binding on checked {
                    value: root.castsShadow
                }
                onToggled: EditorState.setLightCastsShadow(EditorState.selectedTrack, EditorState.selectedClip, checked)
            }

            Column {
                objectName: "lightShadowArea"
                width: parent.width
                spacing: Theme.spacingXs
                visible: root.castsShadow && root.type === "directional"

                SearchAnchor {
                    searchId: "light-shadow-area"
                    title: qsTr("Light shadow area")
                    keywords: "3d shadow directional sun size"
                }
                ThemedLabel {
                    visible: !Theme.touchInput
                    text: qsTr("Shadow area: %1").arg(root.shadowAreaText(areaSlider.pressed ? areaSlider.value : root.shadowArea))
                }
                ThemedSlider {
                    id: areaSlider
                    visible: !Theme.touchInput
                    width: parent.width
                    label: qsTr("Shadow area")
                    from: 0
                    to: root.shadowAreaMax
                    valueFormatter: root.shadowAreaText
                    Binding on value {
                        when: !areaSlider.pressed
                        value: root.shadowArea
                    }
                    onMoved: EditorState.previewSetLightShadowArea(EditorState.selectedTrack,
                                                                   EditorState.selectedClip, value)
                    onPressedChanged: {
                        if (pressed)
                            EditorState.beginPreviewDrag(qsTr("Shadow area"))
                        else
                            EditorState.commitPreviewDrag()
                    }
                }
                AndroidSliderRow {
                    visible: Theme.touchInput
                    width: parent.width
                    label: qsTr("Shadow area")
                    value: root.shadowArea
                    from: 0
                    to: root.shadowAreaMax
                    valueFormatter: root.shadowAreaText
                    resettable: true
                    resetEnabled: root.shadowArea >= 1
                    resetTooltip: qsTr("Automatic")
                    onMoved: v => EditorState.previewSetLightShadowArea(EditorState.selectedTrack,
                                                                        EditorState.selectedClip, v)
                    onDragBegan: EditorState.beginPreviewDrag(qsTr("Shadow area"))
                    onDragEnded: EditorState.commitPreviewDrag()
                    onResetRequested: EditorState.setLightShadowArea(EditorState.selectedTrack,
                                                                     EditorState.selectedClip, 0)
                }
            }

            Flow {
                width: parent.width
                spacing: Theme.spacingSm

                ThemedButton {
                    id: aimButton
                    visible: root.turns
                    text: qsTr("Aim at")
                    tooltip: qsTr("Turn the light towards a clip or the centre of the canvas")
                    onClicked: {
                        aimMenu.targets = EditorState.lightAimTargets()
                        aimMenu.popup(aimButton, 0, aimButton.height + 2)
                    }
                }
                ThemedButton {
                    text: qsTr("Place at view")
                    tooltip: qsTr("Put the light where the 3D view looks from")
                    onClicked: EditorState.preview.placeLightAtView(EditorState.selectedTrack, EditorState.selectedClip)
                }
            }

            ThemedSwitch {
                visible: root.turns
                text: qsTr("Aim at target")
                tooltip: qsTr("Keep the light facing its target. Rotation then turns the light relative to that aim.")
                SearchAnchor {
                    searchId: "light-aim-at-target"
                    title: qsTr("Aim light at target")
                    keywords: "3d look at direction"
                }
                Binding on checked {
                    value: {
                        Reactive.dependsOn(root.clipDataRevision)
                        return root.aiming
                    }
                }
                onToggled: EditorState.setLightAimAtTarget(EditorState.selectedTrack, EditorState.selectedClip, checked)
            }

            LightRow {
                visible: root.aiming
                key: "anchorX"
                label: qsTr("Target X")
                def: root.canvasW / 2
                keyframeList: root.clipData.keyframes.anchorX.points
                sliderFrom: -root.canvasW * 2
                sliderTo: root.canvasW * 3
                unit: "px"
            }
            LightRow {
                visible: root.aiming
                key: "anchorY"
                label: qsTr("Target Y")
                def: root.canvasH / 2
                keyframeList: root.clipData.keyframes.anchorY.points
                sliderFrom: -root.canvasH * 2
                sliderTo: root.canvasH * 3
                unit: "px"
            }
            LightRow {
                visible: root.aiming
                key: "anchorZ"
                label: qsTr("Target Z")
                keyframeList: root.clipData.keyframes.anchorZ.points
                sliderFrom: -4000
                sliderTo: 4000
                unit: "px"
            }

            SearchAnchor {
                searchId: "light-position"
                title: qsTr("Light position")
                keywords: "3d place move"
                target: positionRow
            }
            LightRow {
                id: positionRow
                key: "positionX"
                label: qsTr("Position X")
                def: root.canvasW * 0.25
                keyframeList: root.clipData.keyframes.positionX.points
                sliderFrom: -root.canvasW * 2
                sliderTo: root.canvasW * 3
                unit: "px"
            }
            LightRow {
                key: "positionY"
                label: qsTr("Position Y")
                def: -root.canvasH * 0.25
                keyframeList: root.clipData.keyframes.positionY.points
                sliderFrom: -root.canvasH * 2
                sliderTo: root.canvasH * 3
                unit: "px"
            }
            LightRow {
                key: "z"
                label: qsTr("Position Z")
                def: -root.canvasH
                keyframeList: root.clipData.keyframes.z.points
                sliderFrom: -8000
                sliderTo: 4000
                unit: "px"
            }

            // No roll: turning a light about its own direction changes nothing.
            LightRow {
                visible: root.turns
                key: "rotationX"
                label: qsTr("Rotation X")
                decimals: 1
                keyframeList: root.clipData.keyframes.rotationX.points
                sliderFrom: -180
                sliderTo: 180
                unit: "°"
            }
            LightRow {
                visible: root.turns
                key: "rotationY"
                label: qsTr("Rotation Y")
                decimals: 1
                keyframeList: root.clipData.keyframes.rotationY.points
                sliderFrom: -180
                sliderTo: 180
                unit: "°"
            }
        }
    }

    ThemedContextMenu {
        id: aimMenu
        property list<lightAimTarget> targets

        ThemedMenuItem {
            text: qsTr("Canvas centre")
            onTriggered: EditorState.aimLightAt(EditorState.selectedTrack, EditorState.selectedClip)
        }
        Instantiator {
            model: aimMenu.targets
            delegate: ThemedMenuItem {
                required property lightAimTarget modelData
                text: modelData.name
                onTriggered: EditorState.aimLightAt(EditorState.selectedTrack, EditorState.selectedClip,
                                                    modelData.track, modelData.clip)
            }
            onObjectAdded: (i, object) => aimMenu.insertItem(i + 1, object)
            onObjectRemoved: (i, object) => aimMenu.removeItem(object)
        }
    }
}
