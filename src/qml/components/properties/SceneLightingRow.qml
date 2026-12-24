import QtQuick
import Drift

// How the selected 3D clip takes the scene's light clips, whether it throws shadows from them and, but on
// a 3D scene, how their light is toned, for the model, 3D text and 3D scene inspectors. Hidden on a clip
// that scene lights cannot reach.
Column {
    id: root

    readonly property string mode: EditorState.selectedClipData.sceneLighting
    readonly property var modes: ["off", "add", "replace"]
    // A splat receives shadows and throws none, so it has nothing to switch.
    readonly property bool canCast: mode !== "" && !EditorState.selectedClipData.model3d.isSplat
    // Empty on a 3D scene, which tones its own light in its script.
    readonly property string toneMap: EditorState.selectedClipData.sceneToneMap
    readonly property var toneMaps: ["aces", "agx", "none"]
    readonly property real exposure: EditorState.selectedClipData.sceneExposure
    function exposureText(v: real): string {
        return qsTr("%1×").arg(Number(v).toFixed(2))
    }

    spacing: Theme.spacingXs
    visible: mode !== ""

    ThemedLabel {
        text: qsTr("Scene lights")
        SearchAnchor {
            searchId: "clip-scene-lights"
            title: qsTr("Scene lights on a 3D clip")
            keywords: "light lighting ignore add replace model text scene"
        }
    }

    ThemedComboBox {
        objectName: "sceneLighting"
        width: parent.width
        model: [qsTr("Ignore"), qsTr("Add to own"), qsTr("Instead of own")]
        currentIndex: Math.max(0, root.modes.indexOf(root.mode))
        tooltip: qsTr("What the light clips on the timeline do to this clip: nothing, shine on top of its own lights, or replace them")
        onActivated: EditorState.setClipSceneLighting(EditorState.selectedTrack, EditorState.selectedClip,
                                                      root.modes[currentIndex])
    }

    ThemedSwitch {
        objectName: "castShadow"
        visible: root.canCast
        enabled: root.mode !== "off"
        text: qsTr("Casts shadow")
        tooltip: root.mode === "off"
                 ? qsTr("Turn on scene lights to let this clip throw shadows")
                 : qsTr("Whether this clip throws a shadow onto other clips that take scene lights. A clip fainter than half opacity throws none.")
        SearchAnchor {
            searchId: "clip-cast-shadow"
            title: qsTr("Casts shadow")
            keywords: "light lighting shadow cast model text scene"
        }
        Binding on checked {
            value: EditorState.selectedClipData.castShadow
        }
        onToggled: EditorState.setClipCastShadow(EditorState.selectedTrack, EditorState.selectedClip, checked)
    }

    Column {
        objectName: "sceneToneMapping"
        width: parent.width
        spacing: Theme.spacingXs
        visible: root.toneMap !== ""
        enabled: root.mode !== "off"

        ThemedLabel {
            text: qsTr("Tone map")
            SearchAnchor {
                searchId: "clip-scene-tone-map"
                title: qsTr("Tone map of a lit 3D clip")
                keywords: "tone map tonemap aces agx highlight clip roll off light model text splat"
            }
        }
        ThemedComboBox {
            objectName: "sceneToneMap"
            width: parent.width
            model: [qsTr("ACES"), qsTr("AgX"), qsTr("None")]
            currentIndex: Math.max(0, root.toneMaps.indexOf(root.toneMap))
            tooltip: root.mode === "off"
                     ? qsTr("Turn on scene lights to tone this clip's light")
                     : qsTr("How bright scene light turns into colour: ACES and AgX roll highlights off, None lets them clip to white")
            onActivated: EditorState.setClipSceneToneMap(EditorState.selectedTrack, EditorState.selectedClip,
                                                         root.toneMaps[currentIndex])
        }

        Column {
            width: parent.width
            spacing: Theme.spacingXs

            SearchAnchor {
                searchId: "clip-scene-exposure"
                title: qsTr("Exposure of a lit 3D clip")
                keywords: "exposure brightness light multiplier model text splat"
            }
            ThemedLabel {
                visible: !Theme.touchInput
                text: qsTr("Exposure: %1").arg(root.exposureText(exposureSlider.pressed ? exposureSlider.value : root.exposure))
            }
            ThemedSlider {
                id: exposureSlider
                objectName: "sceneExposure"
                visible: !Theme.touchInput
                width: parent.width
                label: qsTr("Exposure")
                from: 0
                to: 8
                valueFormatter: root.exposureText
                Binding on value {
                    when: !exposureSlider.pressed
                    value: root.exposure
                }
                onMoved: EditorState.previewSetClipSceneExposure(EditorState.selectedTrack, EditorState.selectedClip, value)
                onPressedChanged: {
                    if (pressed)
                        EditorState.beginPreviewDrag(qsTr("Exposure"))
                    else
                        EditorState.commitPreviewDrag()
                }
            }
            AndroidSliderRow {
                visible: Theme.touchInput
                width: parent.width
                label: qsTr("Exposure")
                value: root.exposure
                from: 0
                to: 8
                valueFormatter: root.exposureText
                resettable: true
                resetEnabled: root.exposure !== 1
                onMoved: v => EditorState.previewSetClipSceneExposure(EditorState.selectedTrack, EditorState.selectedClip, v)
                onDragBegan: EditorState.beginPreviewDrag(qsTr("Exposure"))
                onDragEnded: EditorState.commitPreviewDrag()
                onResetRequested: EditorState.setClipSceneExposure(EditorState.selectedTrack, EditorState.selectedClip, 1)
            }
        }
    }
}
