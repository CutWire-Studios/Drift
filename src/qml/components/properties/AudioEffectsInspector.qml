import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Window
import Drift
// Applied audio-effect stack for the selected clip. Browse presets in the
// assets panel Audio FX tab; edit parameters here.
Item {
    id: root

    signal browseAudioEffectsRequested()

    property int clipDataRevision: 0
    readonly property clipView clipData: {
        Reactive.dependsOn(clipDataRevision)
        return EditorState.selectedClipData
    }
    readonly property bool hasSelection: clipData.id !== ""
    readonly property string clipKind: hasSelection ? clipData.kind : ""
    // An audio-effects adjustment is the stack: it is not itself an audio clip, but the tab is
    // only ever offered for one whose linked clip has audio, so there is nothing to gate on.
    readonly property bool hasAudio: clipKind === "audio" || clipKind === "video"
                                     || (clipKind === "adjustment"
                                         && clipData.adjustmentKind === "audioEffects")
    readonly property list<effectView> selectedAudioEffects: EditorState.selectedClipAudioEffects
    readonly property var audioFxCatalog: hasAudio ? EditorState.audioEffectCatalog() : []
    readonly property audioChainView chain: EditorState.selectedClipAudioChain

    height: contentCol.height
    implicitHeight: contentCol.height

    function refreshFields() {}

    Connections {
        target: EditorState
        function onSelectionChanged() { root.clipDataRevision++ }
        function onSelectedClipDataChanged() { root.clipDataRevision++ }
        function onTracksChanged() { root.clipDataRevision++ }
    }

    Column {
        id: contentCol
        width: root.width
        spacing: Theme.spacingXl

        EmptyState {
            visible: !root.hasAudio
            width: parent.width
            compact: true
            glyph: Theme.icons.volumeOff
            title: qsTr("No audio")
            hint: qsTr("Audio effects apply to clips with an audio track.")
        }

        Text {
            visible: root.hasAudio && root.audioFxCatalog.length === 0
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("No audio effects installed. Get the Audio Effects pack from Extras.")
            color: Theme.c.audioEffectsInspector.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }

        ThemedButton {
            visible: root.hasAudio && root.audioFxCatalog.length === 0
            width: parent.width
            text: qsTr("Install audio effects")
            variant: "primary"
            onClicked: ShellBridge.main.openAddonManager("audio-effects")
        }

        EmptyState {
            width: parent.width
            visible: root.hasAudio && root.audioFxCatalog.length > 0
                     && root.selectedAudioEffects.length === 0
            glyph: Theme.icons.audioLines
            title: qsTr("No audio effects yet")
            hint: Theme.touchInput ? qsTr("Tap Browse audio effects and pick a preset.")
                                   : qsTr("Drag a preset from Audio FX onto this clip, or click a preset card.")
            actionText: qsTr("Browse audio effects")
            onActionTriggered: root.browseAudioEffectsRequested()
        }

        Column {
            width: parent.width
            spacing: 10
            visible: root.hasAudio && root.selectedAudioEffects.length > 0

            Text {
                visible: !(Theme.touchInput && Theme.compact)
                width: parent.width
                wrapMode: Text.WordWrap
                text: Theme.touchInput ? qsTr("Move to a time, set a value, then tap the diamond to add a keyframe. With Record keyframes on, dragging a slider also creates them.")
                                   : qsTr("Move to a time, set a value, then click the diamond to add a keyframe. With Record keyframes on, dragging a slider also creates them.")
                color: Theme.c.audioEffectsInspector.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
            }

            Row {
                width: parent.width
                spacing: Theme.spacingMd

                ThemedChip {
                    id: autoKeyChip
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Record keyframes")
                    selected: EditorState.recordKeyframes
                    onClicked: EditorState.recordKeyframes = !EditorState.recordKeyframes
                }

                Text {
                    visible: Theme.touchInput && Theme.compact
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - autoKeyChip.width - parent.spacing
                    wrapMode: Text.WordWrap
                    text: qsTr("Tap a diamond to keyframe a value, or let Auto add one as you drag.")
                    color: Theme.c.audioEffectsInspector.foregroundMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSm
                }
            }
        }

        Column {
            width: parent.width
            spacing: Theme.spacingSm
            visible: root.hasAudio && root.selectedAudioEffects.length > 0

            Flow {
                width: parent.width
                spacing: Theme.spacingMd

                ThemedChip {
                    text: qsTr("Bypass all")
                    selected: root.chain.bypassed
                    tooltip: qsTr("Hear the clip without any of these effects. Settings are kept.")
                    onClicked: EditorState.setAudioEffectsBypassed(
                                   EditorState.selectedTrack, EditorState.selectedClip, !root.chain.bypassed)
                }
                ThemedChip {
                    text: qsTr("A/B: %1").arg(root.chain.slot)
                    selected: root.chain.slot === "B"
                    tooltip: qsTr("Swap this chain with a second one to compare. The second chain is not saved with the project.")
                    onClicked: EditorState.swapAudioChainSlot(EditorState.selectedTrack, EditorState.selectedClip)
                }
                ThemedChip {
                    text: qsTr("Save chain")
                    tooltip: qsTr("Save these audio effects to My chains in the Audio FX browser")
                    onClicked: chainNameDialog.openWith(qsTr("Save audio chain"), "")
                }
            }

            ThemedSwitch {
                text: qsTr("Let it ring")
                checked: root.chain.ring
                tooltip: qsTr("Reverb and echo continue after the clip ends")
                onToggled: EditorState.setAudioEffectsRing(
                               EditorState.selectedTrack, EditorState.selectedClip, checked)
            }
        }

        NameDialog {
            id: chainNameDialog
            placeholder: qsTr("My chain")
            onSubmitted: name => EditorState.saveAudioChainAsPreset(
                             EditorState.selectedTrack, EditorState.selectedClip, name)
        }

        // Integer models: previewSet* rebuilds selectedClipAudioEffects as a new
        // list on every tick. A list model would regenerate delegates and
        // destroy the pressed slider; a count only changes when effects are added/removed.
        SearchAnchor {
            searchId: "audiofx-settings"
            title: qsTr("Audio effect settings")
            keywords: "parameters"
        }
        Repeater {
            model: root.hasAudio ? root.selectedAudioEffects.length : 0
            delegate: Column {
                id: audioEffectCard
                required property int index
                readonly property effectView effectData: root.selectedAudioEffects[index]
                readonly property list<effectParamRow> effectParams: effectData.params
                readonly property bool effectEnabled: effectData.enabled
                property bool moreExpanded: false
                width: root.width
                spacing: 6
                opacity: root.chain.bypassed ? 0.5 : 1

                AudioEffectHeader {
                    card: audioEffectCard
                    inspector: root
                }

                Flow {
                    visible: audioEffectCard.effectData.presets.length > 0
                    width: parent.width
                    spacing: Theme.spacingSm
                    opacity: audioEffectCard.effectEnabled ? 1 : 0.45

                    Repeater {
                        model: audioEffectCard.effectData.presets
                        delegate: ThemedChip {
                            required property var modelData
                            text: modelData.label
                            selected: modelData.id === audioEffectCard.effectData.activePreset
                            onClicked: EditorState.applyAudioEffectPreset(
                                           EditorState.selectedTrack, EditorState.selectedClip,
                                           audioEffectCard.index, modelData.id)
                        }
                    }
                }

                Loader {
                    active: audioEffectCard.effectData.editor === "equalizer"
                    visible: active
                    width: parent.width
                    opacity: audioEffectCard.effectEnabled ? 1 : 0.45
                    sourceComponent: EqualizerEditor {
                        track: EditorState.selectedTrack
                        clip: EditorState.selectedClip
                        effectIndex: audioEffectCard.index
                    }
                }

                // One delegate for both groups: the plain parameters, then the advanced ones behind
                // "More". Each Repeater shows only its half.
                Component {
                    id: paramRowComponent

                    Column {
                        id: audioParamRow
                        property int index: 0
                        readonly property effectParamRow paramData: audioEffectCard.effectParams[index]
                        readonly property bool isEnum: paramData.type === "enum"
                        width: root.width
                        spacing: 4

                        readonly property list<keyframePointView> keyframeList: paramData.keyframes.points
                        readonly property bool animated: keyframeList.length > 0

                        // Switches key the playhead like the video inspector's: animated, a
                        // toggle writes a key; static, it sets the value.
                        Row {
                            visible: !!audioParamRow.paramData.isBoolean
                            width: parent.width
                            spacing: 8
                            ChannelKeyButton {
                                anchors.verticalCenter: parent.verticalCenter
                                keyframeList: audioParamRow.keyframeList
                                label: audioParamRow.paramData.label
                                keyProps: [audioParamRow.paramData.prop]
                                onAddRequested: EditorState.setClipKeyframe(
                                                    EditorState.selectedTrack, EditorState.selectedClip,
                                                    audioParamRow.paramData.prop, EditorState.playheadSeconds,
                                                    audioParamRow.paramData.value ? 1 : 0)
                                onRemoveRequested: EditorState.removeClipKeyframe(
                                                       EditorState.selectedTrack, EditorState.selectedClip,
                                                       audioParamRow.paramData.prop, EditorState.playheadSeconds)
                            }
                            Text {
                                width: parent.width - 48 - 30
                                elide: Text.ElideRight
                                text: audioParamRow.paramData.label
                                color: Theme.c.audioEffectsInspector.foregroundMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            ThemedSwitch {
                                anchors.verticalCenter: parent.verticalCenter
                                checked: audioParamRow.animated
                                         ? EditorState.propertyValueAt(
                                               EditorState.selectedTrack, EditorState.selectedClip,
                                               audioParamRow.paramData.prop,
                                               EditorState.inspectorPlayheadSeconds,
                                               audioParamRow.paramData.value ? 1 : 0) > 0.5
                                         : !!audioParamRow.paramData.value
                                onToggled: audioParamRow.animated
                                           ? EditorState.setClipKeyframe(
                                                 EditorState.selectedTrack, EditorState.selectedClip,
                                                 audioParamRow.paramData.prop, EditorState.playheadSeconds,
                                                 checked ? 1 : 0)
                                           : EditorState.setAudioEffectParam(
                                                 EditorState.selectedTrack, EditorState.selectedClip,
                                                 audioEffectCard.index, audioParamRow.paramData.key,
                                                 checked ? 1 : 0)
                            }
                        }

                        // A choice is stored as the option's index and never keyed.
                        Column {
                            visible: audioParamRow.isEnum
                            width: parent.width
                            spacing: 4
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: audioParamRow.paramData.label
                                color: Theme.c.audioEffectsInspector.foregroundMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                            }
                            ThemedComboBox {
                                width: parent.width
                                model: audioParamRow.paramData.options
                                currentIndex: Math.round(Number(audioParamRow.paramData.value) || 0)
                                onActivated: index => EditorState.setAudioEffectParam(
                                                 EditorState.selectedTrack, EditorState.selectedClip,
                                                 audioEffectCard.index, audioParamRow.paramData.key, index)
                            }
                        }

                        PropertyKeyframeRow {
                            visible: !audioParamRow.paramData.isBoolean && !audioParamRow.isEnum
                            width: parent.width
                            // `def` is the param's static value, which the row falls back to
                            // whenever the track holds no keys.
                            propDef: ({
                                key: audioParamRow.paramData.prop || "",
                                label: audioParamRow.paramData.label,
                                def: audioParamRow.paramData.value,
                                decimals: Math.abs(audioParamRow.paramData.max
                                                   - audioParamRow.paramData.min) >= 10 ? 1 : 2
                            })
                            keyframeList: audioParamRow.keyframeList
                            useSlider: true
                            editableWhilePlaying: true
                            sliderFrom: audioParamRow.paramData.min
                            sliderTo: audioParamRow.paramData.max
                            sliderStep: audioParamRow.paramData.step
                            logScale: audioParamRow.paramData.logScale
                            unit: audioParamRow.paramData.unit
                        }

                        Flow {
                            visible: audioParamRow.paramData.tempoSync
                            width: parent.width
                            spacing: Theme.spacingSm

                            ThemedChip {
                                text: qsTr("1/4")
                                enabled: EditorState.beatsAvailable
                                onClicked: EditorState.setAudioEffectTempoSync(
                                               EditorState.selectedTrack, EditorState.selectedClip,
                                               audioEffectCard.index, audioParamRow.paramData.key, "1/4")
                            }
                            ThemedChip {
                                text: qsTr("1/8")
                                enabled: EditorState.beatsAvailable
                                onClicked: EditorState.setAudioEffectTempoSync(
                                               EditorState.selectedTrack, EditorState.selectedClip,
                                               audioEffectCard.index, audioParamRow.paramData.key, "1/8")
                            }
                            ThemedChip {
                                text: qsTr("1/8 dotted")
                                enabled: EditorState.beatsAvailable
                                onClicked: EditorState.setAudioEffectTempoSync(
                                               EditorState.selectedTrack, EditorState.selectedClip,
                                               audioEffectCard.index, audioParamRow.paramData.key, "1/8d")
                            }
                            ThemedChip {
                                text: qsTr("1/8 triplet")
                                enabled: EditorState.beatsAvailable
                                onClicked: EditorState.setAudioEffectTempoSync(
                                               EditorState.selectedTrack, EditorState.selectedClip,
                                               audioEffectCard.index, audioParamRow.paramData.key, "1/8t")
                            }
                        }

                        Row {
                            visible: audioParamRow.paramData.tempoSync && !EditorState.beatsAvailable
                            width: parent.width
                            spacing: Theme.spacingMd
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - detectBeatsButton.width - parent.spacing
                                wrapMode: Text.WordWrap
                                text: qsTr("Detect beats first to sync to the tempo.")
                                color: Theme.c.audioEffectsInspector.foregroundMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSizeXs
                            }
                            ThemedButton {
                                id: detectBeatsButton
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Detect beats")
                                onClicked: EditorState.analyzeBeats(0, EditorState.durationSeconds)
                            }
                        }
                    }
                }

                Column {
                    width: parent.width
                    spacing: 4
                    opacity: audioEffectCard.effectEnabled ? 1 : 0.45

                    Repeater {
                        model: audioEffectCard.effectParams.length
                        delegate: Loader {
                            required property int index
                            visible: !audioEffectCard.effectParams[index].advanced
                            sourceComponent: paramRowComponent
                            onLoaded: item.index = index
                        }
                    }

                    CollapsibleSectionHeader {
                        visible: audioEffectCard.effectData.hasAdvanced
                        title: qsTr("More")
                        expanded: audioEffectCard.moreExpanded
                        showSeparator: false
                        onExpandToggled: audioEffectCard.moreExpanded = !audioEffectCard.moreExpanded
                    }

                    Repeater {
                        model: audioEffectCard.moreExpanded ? audioEffectCard.effectParams.length : 0
                        delegate: Loader {
                            required property int index
                            visible: audioEffectCard.effectParams[index].advanced
                            sourceComponent: paramRowComponent
                            onLoaded: item.index = index
                        }
                    }
                }
            }
        }
    }
}
