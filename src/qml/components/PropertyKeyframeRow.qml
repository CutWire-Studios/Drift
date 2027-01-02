import QtQuick
import QtQuick.Controls.Basic
import Drift

// One animatable-property control for the clip inspector: keyframe diamond +
// label on top, value field / slider below. Tracks playhead and project edits
// (including WYSIWYG preview drags) so the readout stays live.
Column {
    id: root

    required property keyframePropDef propDef
    required property list<keyframePointView> keyframeList
    property string aspectPartnerKey: "" // when set, edits also scale this property by the ratio taken at edit start
    property real aspectPartnerDef: 0
    property real aspectRatio: 1
    property string linkedPropKey: ""   // partner property whose keyframes stay in lockstep (e.g. x with y)
    // The phone shell opens easing in a bottom sheet instead of the popup.
    property bool useSheet: ShellBridge.phoneShell

    // When true, the value is edited through a slider + readout instead of a
    // numeric text field. Drags are coalesced into a single undo entry via
    // begin/commit preview drag.
    property bool useSlider: false
    property real sliderFrom: 0
    property real sliderTo: 1
    // Snaps the slider to multiples of this (whole-number effect params); 0 is continuous.
    property real sliderStep: 0
    // A logarithmic slider over sliderFrom..sliderTo (sliderFrom > 0): the thumb position is
    // mapped by EditorState.logSliderPosition/logSliderValue, the stored value stays linear.
    property bool logScale: false
    property var sliderGradient: []
    // A rotation: the value is unbounded, the slider covers the angle within the current turn
    // (sliderFrom..sliderTo should be -180..180) and a turns field beside it counts whole turns.
    property bool turns: false
    // Static values can be dragged during playback. Keyed ones (or any with Record keyframes on)
    // stay locked: the write lands at the moving playhead, dropping a key per move.
    property bool editableWhilePlaying: false
    property bool percent: false
    // Stored value times this is what the row shows and accepts (a scale factor edited as pixels).
    property real displayFactor: 1
    // Phone layout: a reset button after the readout, running this EditorState transform group reset.
    property string resetGroup: ""
    property string unit: "" // e.g. "°" — appended to the numeric readout
    // Show the slider readout in decibels with the percentage after it, for gain properties
    // where dB is the scale the value is actually read on. Only meaningful with `percent`,
    // and deliberately display-only: the stored value, the slider taper and typed input all
    // stay linear amplitude.
    property bool decibels: false
    // Phone rows only: extra controls (a link toggle) after the readout.
    default property alias trailing: compactExtra.data

    // An animated property is tinted with its curve colour so the row, its chip and its curve on
    // the keyframe strip read as one series. Clicking the label switches the animation off without
    // discarding the keys — the property then holds its first key's value.
    readonly property bool animated: keyframeList.length > 0
    readonly property bool keyframesEnabled: {
        Reactive.dependsOn(valueRevision)
        return EditorState.clipPropertyKeyframesEnabled(
                   EditorState.selectedTrack, EditorState.selectedClip, propDef.key)
    }
    readonly property color graphColor: Theme.keyframeCurveColor(propDef.key)

    spacing: compactRow ? 0 : (Theme.touchInput ? Theme.spacingXs : 4)

    // On a phone the readout joins the label above the slider and the slider takes the full width,
    // and the key buttons grow to finger size.
    readonly property bool phoneLayout: Theme.touchInput && useSlider
    // On a phone each property is one line: key button, label, slider, readout.
    readonly property bool compactRow: Theme.phone && useSlider
    readonly property real keyButtonSize: Theme.touchInput ? (Theme.phone ? Theme.androidIconButtonVisual : Theme.androidMinTouchTarget) : 24
    readonly property real navButtonSize: Theme.touchInput ? (Theme.phone ? 28 : Theme.androidMinTouchTarget - Theme.spacingMd) : 20

    // Bumped whenever external state that affects the displayed value changes.
    // TextField/Slider bindings are fragile once the user interacts; this forces
    // a refresh from WYSIWYG preview drags and playhead moves.
    property int valueRevision: 0
    property bool editing: false
    property real liveValue: 0
    // Set while another control (a preview handle, a twin slider) is dragging this property.
    // Those drags skip tracksChanged, so propDef.def is stale until they commit and the value
    // has to come from the engine.
    property bool liveSynced: false

    readonly property var activeKey: {
        Reactive.dependsOn(valueRevision)
        return keyframeAtPlayhead()
    }
    readonly property real currentValue: {
        Reactive.dependsOn(valueRevision)
        Reactive.dependsOn(liveSynced)
        Reactive.dependsOn(keyframeList)
        return valueAtPlayhead()
    }
    readonly property real displayedValue: editing ? liveValue : currentValue
    readonly property real shownTurns: turns ? Manip.rotationTurns(displayedValue) : 0
    // The turn a slider drag works within, taken at its press.
    property real sliderTurns: 0

    function withinTurn(v) {
        return v - Manip.rotationTurns(v) * 360
    }

    function setTurns(n) {
        commitValue(n * 360 + withinTurn(currentValue))
    }

    function bumpValue() {
        liveSynced = false
        valueRevision++
        syncEditors()
    }

    function matchesKey(keys) {
        const key = propDef.key
        for (let i = 0; i < keys.length; ++i) {
            const k = keys[i]
            if (k === key || (k.endsWith(".*") && key.startsWith(k.slice(0, -1))))
                return true
        }
        return false
    }

    function syncEditors() {
        if (editing)
            return
        // Slider value tracks currentValue via Binding when !pressed; assigning
        // here would break that Binding the same way a live `value:` does.
        if (!useSlider && !valueField.activeFocus)
            valueField.text = formatValue(currentValue)
    }

    function formatValue(v) {
        if (percent)
            return Math.round(v * 100).toString()
        return Number(v * displayFactor).toFixed(propDef.decimals)
    }

    function parseInput(text) {
        const v = parseFloat(text)
        if (isNaN(v))
            return NaN
        return percent ? v / 100 : v / displayFactor
    }

    function displayReadout(v) {
        if (turns)
            v = withinTurn(v)
        if (percent)
            return Math.round(v * 100) + "%"
        const body = Number(v * displayFactor).toFixed(propDef.decimals)
        return unit.length > 0 ? body + unit : body
    }

    function formatDb(v) {
        if (v <= 0)
            return "-∞ dB"
        const db = 20 * Math.log10(v)
        return (db > 0.05 ? "+" : "") + db.toFixed(1) + " dB"
    }

    // The slider's own readout. Kept separate from displayReadout because the typed-value
    // popup uses that one for its range label, where "-∞ dB (0%)–+6.0 dB (200%)" is unreadable.
    function sliderReadout(v) {
        if (!decibels)
            return displayReadout(v)
        return formatDb(v) + " (" + Math.round(v * 100) + "%)"
    }

    // Asks the engine rather than reimplementing evaluateAt here. This used to be a JS mirror
    // of the interpolation math that had to be kept in sync with Keyframe.h by hand — which
    // stopped being tractable once keys grew individual bezier tangents.
    //
    // The playhead is read only past the early returns, and as the inspector's throttled copy:
    // a binding depends on what it actually read, so a row with no keys never re-evaluates for
    // playback at all.
    function valueAtPlayhead() {
        // A static value is the same at every time, so it is read at 0 and playback never touches it.
        if (!liveSynced && keyframeList.length === 0)
            return EditorState.propertyValueAt(EditorState.selectedTrack, EditorState.selectedClip,
                                               propDef.key, 0, propDef.def)
        return EditorState.propertyValueAt(EditorState.selectedTrack, EditorState.selectedClip,
                                           propDef.key, EditorState.inspectorPlayheadSeconds,
                                           propDef.def)
    }

    function keyframeAtPlayhead() {
        if (keyframeList.length === 0)
            return null

        const t = EditorState.inspectorPlayheadSeconds
        const tolerance = EditorState.keyframeToleranceSeconds
        let best = null
        for (let i = 0; i < keyframeList.length; ++i) {
            const kf = keyframeList[i]
            const delta = Math.abs(kf.seconds - t)
            if (delta <= tolerance && (!best || delta < Math.abs(best.seconds - t)))
                best = kf
        }
        return best
    }

    // Value per pixel of scrub and per arrow/wheel nudge. A continuous slider crosses its range
    // in about 200 px; a typed field moves by its last displayed digit.
    readonly property real scrubStep: {
        const precision = percent ? 0.01 : Math.pow(10, -propDef.decimals) / displayFactor
        if (!useSlider)
            return precision
        return sliderStep > 0 ? sliderStep : Math.max(precision, (sliderTo - sliderFrom) / 200)
    }
    readonly property bool scrubLocked: EditorState.playing
                                        && (!editableWhilePlaying || animated || EditorState.recordKeyframes)
    property real scrubStart: 0
    property real sliderStart: 0
    property real partnerStart: 0
    property bool offsetDrag: false

    function limitValue(v) {
        if (useSlider && !turns) {
            v = Math.max(sliderFrom, Math.min(sliderTo, v))
            if (sliderStep > 0)
                v = sliderFrom + Math.round((v - sliderFrom) / sliderStep) * sliderStep
        }
        if (displayFactor !== 1)
            return Number((v * displayFactor).toFixed(propDef.decimals)) / displayFactor
        return Number(v.toFixed(percent ? 2 : propDef.decimals))
    }

    function captureAspect() {
        if (aspectPartnerKey === "")
            return
        const own = currentValue
        const partner = EditorState.propertyValueAt(EditorState.selectedTrack, EditorState.selectedClip,
                                                    aspectPartnerKey, EditorState.inspectorPlayheadSeconds,
                                                    aspectPartnerDef)
        aspectRatio = own > 0 ? partner / own : 1
        partnerStart = partner
    }

    // Alt-drag of a slider on an animated property shifts every key by the drag's delta instead
    // of keying at the playhead. Alt is read at press so the mode cannot flip mid-drag.
    function previewSliderValue(v) {
        if (!offsetDrag) {
            EditorState.previewSetClipKeyframe(EditorState.selectedTrack, EditorState.selectedClip,
                                               propDef.key, EditorState.playheadSeconds, v)
            previewPartner(v)
            return
        }
        const deltas = {}
        deltas[propDef.key] = v - sliderStart
        if (aspectPartnerKey !== "")
            deltas[aspectPartnerKey] = Math.max(0.05, Math.min(1, v * aspectRatio)) - partnerStart
        EditorState.previewOffsetClipKeyframes(EditorState.selectedTrack, EditorState.selectedClip, deltas)
    }

    function previewPartner(v) {
        if (aspectPartnerKey === "")
            return
        EditorState.previewSetClipKeyframe(EditorState.selectedTrack, EditorState.selectedClip,
                                           aspectPartnerKey, EditorState.playheadSeconds,
                                           Math.max(0.05, Math.min(1, v * aspectRatio)))
    }

    function beginScrub() {
        captureAspect()
        editing = true
        liveValue = currentValue
        scrubStart = currentValue
        EditorState.showKeyframeGraphProperty(propDef.key)
        EditorState.beginPreviewDrag(qsTr("Edit %1").arg(propDef.label))
    }

    function scrubTo(steps) {
        liveValue = limitValue(scrubStart + steps * scrubStep)
        if (!useSlider)
            valueField.text = formatValue(liveValue)
        EditorState.previewSetClipKeyframe(EditorState.selectedTrack, EditorState.selectedClip,
                                           propDef.key, EditorState.playheadSeconds, liveValue)
        previewPartner(liveValue)
    }

    function endScrub() {
        EditorState.commitPreviewDrag()
        editing = false
        syncEditors()
    }

    // Arrow keys and the wheel while a field is focused: step from what is typed and commit.
    function nudge(field, steps) {
        const typed = parseInput(field.text)
        const v = limitValue((isNaN(typed) ? currentValue : typed) + steps * scrubStep)
        liveValue = v
        field.text = formatValue(v)
        commitValue(v)
    }

    function commitValue(v) {
        if (isNaN(v))
            return
        EditorState.showKeyframeGraphProperty(root.propDef.key)
        if (root.aspectPartnerKey !== "") {
            root.captureAspect()
            EditorState.beginPreviewDrag(qsTr("Edit %1").arg(root.propDef.label))
            EditorState.previewSetClipKeyframe(EditorState.selectedTrack, EditorState.selectedClip,
                                               root.propDef.key, EditorState.playheadSeconds, v)
            root.previewPartner(v)
            EditorState.commitPreviewDrag()
            return
        }
        EditorState.setClipPropertyValue(
            EditorState.selectedTrack, EditorState.selectedClip, root.propDef.key,
            EditorState.playheadSeconds, v)
    }

    function addKeyAtPlayhead() {
        if (EditorState.recordKeyframes) {
            EditorState.showKeyframeGraphProperty(root.propDef.key)
            if (root.aspectPartnerKey === "") {
                EditorState.setClipKeyframe(
                    EditorState.selectedTrack, EditorState.selectedClip, root.propDef.key,
                    EditorState.playheadSeconds, root.currentValue)
                return
            }
            const partner = EditorState.propertyValueAt(
                EditorState.selectedTrack, EditorState.selectedClip,
                root.aspectPartnerKey, EditorState.inspectorPlayheadSeconds, root.aspectPartnerDef)
            EditorState.beginEditGroup()
            EditorState.setClipKeyframe(
                EditorState.selectedTrack, EditorState.selectedClip, root.propDef.key,
                EditorState.playheadSeconds, root.currentValue)
            EditorState.setClipKeyframe(
                EditorState.selectedTrack, EditorState.selectedClip, root.aspectPartnerKey,
                EditorState.playheadSeconds, partner)
            EditorState.endEditGroup(qsTr("Add keyframes"))
        } else {
            root.commitValue(root.currentValue)
        }
    }

    // Read from the engine: the segment's easing is not a field on the key, and the preset
    // match is what the button's tooltip names.
    readonly property var easingState: {
        Reactive.dependsOn(valueRevision)
        if (!activeKey || keyframeList.length < 2)
            return ({})
        return EditorState.keyframeSegmentEasing(EditorState.selectedTrack, EditorState.selectedClip,
                                                 propDef.key, activeKey.seconds)
    }
    readonly property string easingLabel: {
        Reactive.dependsOn(valueRevision)
        const id = easingState.presetId
        if (!id)
            return qsTr("Custom")
        const presets = EditorState.easingPresets()
        for (let i = 0; i < presets.length; ++i) {
            if (presets[i].id === id)
                return presets[i].label
        }
        return qsTr("Custom")
    }

    function openEasingPicker() {
        EditorState.showKeyframeGraphProperty(root.propDef.key)
        if (root.useSheet) {
            ShellBridge.easingSheetRequested(EditorState.selectedTrack, EditorState.selectedClip,
                                             root.propDef.key, root.propDef.label, activeKey.seconds)
            return
        }
        easingPopupLoader.active = true
        (easingPopupLoader.item as EasingPickerPopup).openFor(EditorState.selectedTrack, EditorState.selectedClip,
                                                              root.propDef.key, activeKey.seconds)
    }

    readonly property real keyNavTolerance: EditorState.keyframeToleranceSeconds

    function prevKeyframeSeconds(t) {
        for (let i = keyframeList.length - 1; i >= 0; --i) {
            if (keyframeList[i].seconds < t - keyNavTolerance)
                return keyframeList[i].seconds
        }
        return -1
    }

    function nextKeyframeSeconds(t) {
        for (let i = 0; i < keyframeList.length; ++i) {
            if (keyframeList[i].seconds > t + keyNavTolerance)
                return keyframeList[i].seconds
        }
        return -1
    }

    readonly property bool hasPrevKeyframe: prevKeyframeSeconds(EditorState.inspectorPlayheadSeconds) >= 0
    readonly property bool hasNextKeyframe: nextKeyframeSeconds(EditorState.inspectorPlayheadSeconds) >= 0

    function goToPrevKeyframe() {
        const target = prevKeyframeSeconds(EditorState.inspectorPlayheadSeconds)
        if (target >= 0)
            EditorState.playheadSeconds = target
    }

    function goToNextKeyframe() {
        const target = nextKeyframeSeconds(EditorState.inspectorPlayheadSeconds)
        if (target >= 0)
            EditorState.playheadSeconds = target
    }

    Connections {
        target: EditorState
        function onSelectedClipDataChanged() { root.bumpValue() }
        function onTracksChanged() { root.bumpValue() }
        function onEasingPresetsChanged() { root.valueRevision++ }
        function onClipPropertiesPreviewed(trackIndex, clipIndex, keys) {
            if (root.editing || !root.matchesKey(keys))
                return
            root.liveSynced = true
            root.valueRevision++
            root.syncEditors()
        }
    }

    // Tells the keyframe hotkeys (insertKeyframe / deleteKeyframe) which row the pointer is on.
    HoverHandler {
        id: keyHover
        property int hoverTrack: -1
        property int hoverClip: -1
        onHoveredChanged: {
            if (hovered) {
                hoverTrack = EditorState.selectedTrack
                hoverClip = EditorState.selectedClip
            }
            EditorState.keyframes.setPropertyHover(hovered, hoverTrack, hoverClip, [root.propDef.key])
        }
    }

    Component.onDestruction: {
        if (valueSlider.pressed)
            EditorState.commitPreviewDrag()
        if (keyHover.hovered)
            EditorState.keyframes.setPropertyHover(false, keyHover.hoverTrack, keyHover.hoverClip, [root.propDef.key])
    }

    Component.onCompleted: syncEditors()
    onKeyframeListChanged: bumpValue()
    onCurrentValueChanged: syncEditors()

    Item {
        visible: !root.compactRow
        width: root.width
        height: Math.max(headerRow.height, root.phoneLayout ? headerReadout.height : 0, headerReset.visible ? headerReset.height : 0)

        IconButton {
            id: headerReset
            visible: root.phoneLayout && root.resetGroup !== ""
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            buttonSize: Theme.androidMinTouchTarget
            iconSize: Theme.iconSizeBase
            glyph: Theme.icons.reset
            Accessible.name: qsTr("Reset %1").arg(root.propDef.label.toLowerCase())
            onClicked: EditorState.resetClipTransformGroup(
                           EditorState.selectedTrack, EditorState.selectedClip, root.resetGroup)
        }

        Item {
            id: headerReadout
            anchors.right: headerReset.visible ? headerReset.left : parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: root.phoneLayout ? readoutBox.width : 0
            height: root.phoneLayout ? readoutBox.height : 0
        }

        Row {
            id: headerRow
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            spacing: 6

            KeyframeDiamond {
                id: diamond
                anchors.verticalCenter: parent.verticalCenter
                visible: !root.phoneLayout || root.animated
                accentColor: root.graphColor
                animated: root.animated
                keysEnabled: root.keyframesEnabled
                tooltip: !root.animated
                         ? qsTr("%1 has no keyframes yet").arg(root.propDef.label)
                         : (root.keyframesEnabled
                            ? qsTr("Turn off %1's keyframes — they are kept, but stop animating")
                              .arg(root.propDef.label)
                            : qsTr("Turn %1's keyframes back on").arg(root.propDef.label))
                onToggled: EditorState.toggleClipPropertyKeyframesEnabled(
                               EditorState.selectedTrack, EditorState.selectedClip, root.propDef.key)
            }

            Item {
                id: labelZone
                anchors.verticalCenter: parent.verticalCenter
                height: labelText.implicitHeight
                width: Math.max(24, parent.width - diamond.width
                                      - (easingButton.visible ? easingButton.width + parent.spacing : 0)
                                      - (root.phoneLayout ? headerReadout.width + parent.spacing : 0)
                                      - (headerReset.visible ? headerReset.width : 0)
                                      - parent.spacing)

                Text {
                    id: labelText
                    text: root.propDef.label
                    color: root.animated && root.keyframesEnabled || root.phoneLayout
                           ? Theme.c.propertyKeyframeRow.foreground
                           : Theme.c.propertyKeyframeRow.foregroundMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: root.phoneLayout ? Theme.fontSizeSm : Theme.fontSizeXs
                    font.weight: root.animated && root.keyframesEnabled ? Font.Medium : Font.Normal
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    width: Math.min(implicitWidth + 2, parent.width)
                }
            }

            Item {
                id: easingButton
                readonly property real buttonSize: Theme.touchInput ? (Theme.phone ? 28 : Theme.androidMinTouchTarget - Theme.spacingMd) : 22
                parent: root.compactRow ? valueRow : headerRow
                visible: root.activeKey !== null && root.keyframeList.length >= 2
                anchors.verticalCenter: parent.verticalCenter
                width: buttonSize
                height: buttonSize

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.c.propertyKeyframeRow.radius
                    color: easingArea.containsMouse ? Theme.c.propertyKeyframeRow.backgroundHover
                                                    : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
                    }
                }

                EasingThumb {
                    anchors.centerIn: parent
                    width: easingButton.buttonSize - 4
                    height: easingButton.buttonSize - 4
                    showBackground: false
                    samples: root.easingState.samples ? root.easingState.samples : []
                    curveColor: root.graphColor
                }

                MouseArea {
                    id: easingArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.openEasingPicker()
                    onWheel: (wheel) => { wheel.accepted = false }
                }

                ThemedToolTip {
                    text: qsTr("Easing: %1 — click to change").arg(root.easingLabel)
                    visible: easingArea.containsMouse
                }

                Loader {
                    id: easingPopupLoader
                    active: false
                    sourceComponent: EasingPickerPopup {
                        anchorItem: easingButton
                        propLabel: root.propDef.label
                    }
                }
            }
        }
    }

    // --- Value row: add/remove a key at the playhead, then the editor ---------
    Row {
        id: valueRow
        width: root.width
        spacing: 6
        // Width left for the editor once the key button has taken its share.
        readonly property real editorWidth: width - (root.animated ? keyframeNavRow.width : singleKeyButton.width) - spacing
                                            - (root.compactRow ? compactLabel.width + spacing + compactReset.width
                                                                 + (compactReset.visible ? spacing : 0)
                                                                 + (compactExtra.children.length > 0 ? compactExtra.width + spacing : 0)
                                                                 + (easingButton.visible ? easingButton.width + spacing : 0)
                                                               : 0)

        Row {
            id: keyframeNavRow
            spacing: Theme.touchInput ? 0 : 2
            anchors.verticalCenter: parent.verticalCenter
            visible: root.animated

            IconButton {
                id: prevKeyButton
                buttonSize: root.navButtonSize
                iconSize: root.phoneLayout ? Theme.iconSizeBase : 12
                glyph: Theme.icons.chevronLeft
                tooltip: qsTr("Previous keyframe")
                enabled: root.hasPrevKeyframe
                onClicked: {
                    EditorState.showKeyframeGraphProperty(root.propDef.key)
                    root.goToPrevKeyframe()
                }
            }

            ChannelKeyButton {
                id: keyButton
                width: root.keyButtonSize
                height: root.keyButtonSize
                anchors.verticalCenter: parent.verticalCenter
                keyframeList: root.keyframeList
                label: root.propDef.label
                onAddRequested: root.addKeyAtPlayhead()
                onRemoveRequested: {
                    EditorState.showKeyframeGraphProperty(root.propDef.key)
                    EditorState.removeClipKeyframe(
                        EditorState.selectedTrack, EditorState.selectedClip, root.propDef.key,
                        root.activeKey.seconds)
                }
            }

            IconButton {
                id: nextKeyButton
                buttonSize: root.navButtonSize
                iconSize: root.phoneLayout ? Theme.iconSizeBase : 12
                glyph: Theme.icons.chevronRight
                tooltip: qsTr("Next keyframe")
                enabled: root.hasNextKeyframe
                onClicked: {
                    EditorState.showKeyframeGraphProperty(root.propDef.key)
                    root.goToNextKeyframe()
                }
            }
        }

        ChannelKeyButton {
            id: singleKeyButton
            visible: !root.animated
            anchors.verticalCenter: parent.verticalCenter
            width: root.keyButtonSize
            height: root.keyButtonSize
            keyframeList: root.keyframeList
            label: root.propDef.label
            onAddRequested: root.addKeyAtPlayhead()
        }

        Row {
            id: compactLabel
            visible: root.compactRow
            width: root.compactRow ? Theme.phoneLabelWidth : 0
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            KeyframeDiamond {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.animated
                accentColor: root.graphColor
                animated: root.animated
                keysEnabled: root.keyframesEnabled
                tooltip: root.keyframesEnabled
                         ? qsTr("Turn off %1's keyframes — they are kept, but stop animating")
                           .arg(root.propDef.label)
                         : qsTr("Turn %1's keyframes back on").arg(root.propDef.label)
                onToggled: EditorState.toggleClipPropertyKeyframesEnabled(
                               EditorState.selectedTrack, EditorState.selectedClip, root.propDef.key)
            }

            Text {
                width: parent.width - (root.animated ? Theme.iconSizeBase + parent.spacing : 0)
                anchors.verticalCenter: parent.verticalCenter
                text: root.propDef.label
                elide: Text.ElideRight
                color: Theme.c.propertyKeyframeRow.foreground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
                font.weight: root.animated && root.keyframesEnabled ? Font.Medium : Font.Normal
            }
        }

        Item {
            visible: !root.useSlider
            width: valueRow.editorWidth
            height: 30

            ThemedTextField {
                id: valueField
                anchors.fill: parent
                verticalAlignment: TextInput.AlignVCenter
                text: root.formatValue(root.currentValue)
                rightPadding: root.unit.length > 0 || root.percent ? 22 : 8
                onEditingFinished: {
                    const v = root.parseInput(text)
                    root.editing = false
                    if (!isNaN(v))
                        root.commitValue(v)
                    text = root.formatValue(root.currentValue)
                }
                onActiveFocusChanged: {
                    if (activeFocus) {
                        root.editing = true
                        root.liveValue = root.currentValue
                    } else {
                        root.editing = false
                        text = root.formatValue(root.currentValue)
                    }
                }
                onTextEdited: {
                    const v = root.parseInput(text)
                    if (!isNaN(v))
                        root.liveValue = v
                }
                Keys.onUpPressed: event => root.nudge(valueField, event.modifiers & Qt.ShiftModifier ? 10 : 1)
                Keys.onDownPressed: event => root.nudge(valueField, event.modifiers & Qt.ShiftModifier ? -10 : -1)

                ScrubArea {
                    anchors.fill: parent
                    enabled: !root.scrubLocked
                    editing: valueField.activeFocus
                    onScrubStarted: root.beginScrub()
                    onScrubbed: steps => root.scrubTo(steps)
                    onScrubFinished: root.endScrub()
                    onActivated: {
                        valueField.forceActiveFocus()
                        valueField.selectAll()
                    }
                    onWheelStepped: steps => root.nudge(valueField, steps)
                }
            }

            Text {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                visible: root.unit.length > 0 || root.percent
                text: root.percent ? "%" : root.unit
                color: Theme.c.propertyKeyframeRow.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
                z: 1
            }
        }

        // Slider (opt-in), in place of the numeric field.
        Row {
            id: sliderRow
            visible: root.useSlider
            width: valueRow.editorWidth
            spacing: 8

            ThemedSlider {
                id: valueSlider
                lockWhilePlaying: !root.editableWhilePlaying || root.animated || EditorState.recordKeyframes
                label: root.propDef.label
                width: (root.compactRow ? parent.width - readoutBox.width - parent.spacing
                                        : (root.phoneLayout ? parent.width : parent.width - readoutBox.width - parent.spacing))
                       - (turnsBox.visible ? turnsBox.width + parent.spacing : 0)
                height: root.compactRow ? Theme.androidControlHeight
                                        : (root.phoneLayout ? Theme.androidRowHeight : implicitHeight)
                containmentMask: root.compactRow ? sliderHit : null
                Item {
                    id: sliderHit
                    anchors.fill: parent
                    anchors.topMargin: -(Theme.androidMinTouchTarget - valueSlider.height) / 2
                    anchors.bottomMargin: anchors.topMargin
                }
                anchors.verticalCenter: parent.verticalCenter
                from: root.logScale ? 0 : root.sliderFrom
                to: root.logScale ? 1 : root.sliderTo
                stepSize: root.logScale ? 0 : root.sliderStep
                SurfaceLearnArea {
                    propKey: root.propDef.key
                    label: root.propDef.label
                    from: root.sliderFrom
                    to: root.sliderTo
                }
                // Keep the playhead/model binding off while pressed — same as
                // PreviewPanel scrub — so preview ticks cannot fight the drag.
                // displayedValue, so a scrub on the readout moves the thumb along with it.
                Binding on value {
                    when: !valueSlider.pressed
                    value: root.logScale ? EditorState.logSliderPosition(root.displayedValue, root.sliderFrom, root.sliderTo)
                                 : root.turns ? root.withinTurn(root.displayedValue) : root.displayedValue
                }
                Canvas {
                    id: gradientTrack
                    x: valueSlider.leftPadding
                    y: valueSlider.topPadding + valueSlider.availableHeight / 2 - height / 2
                    width: valueSlider.availableWidth
                    height: Theme.spacingSm
                    z: -0.5
                    visible: root.sliderGradient.length >= 2
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    Connections {
                        target: root
                        function onSliderGradientChanged() { gradientTrack.requestPaint() }
                    }
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        const stops = root.sliderGradient
                        if (!stops || stops.length < 2 || width < 2)
                            return
                        const g = ctx.createLinearGradient(0, 0, width, 0)
                        for (let i = 0; i < stops.length; ++i)
                            g.addColorStop(i / (stops.length - 1), String(stops[i]))
                        const r = height / 2
                        ctx.fillStyle = g
                        ctx.beginPath()
                        ctx.moveTo(r, 0)
                        ctx.lineTo(width - r, 0)
                        ctx.arc(width - r, r, r, -Math.PI / 2, Math.PI / 2)
                        ctx.lineTo(r, height)
                        ctx.arc(r, r, r, Math.PI / 2, 3 * Math.PI / 2)
                        ctx.closePath()
                        ctx.fill()
                    }
                }
                onMoved: {
                    // Keyboard nudges arrive without a press.
                    if (!pressed) {
                        root.captureAspect()
                        root.sliderTurns = root.shownTurns
                        EditorState.showKeyframeGraphProperty(root.propDef.key)
                    }
                    const v = root.logScale ? EditorState.logSliderValue(value, root.sliderFrom, root.sliderTo)
                                            : root.turns ? root.sliderTurns * 360 + value : value
                    root.liveValue = v
                    root.previewSliderValue(v)
                }
                onPressedChanged: {
                    if (pressed) {
                        root.captureAspect()
                        root.sliderTurns = root.shownTurns
                        root.editing = true
                        root.liveValue = root.logScale ? EditorState.logSliderValue(value, root.sliderFrom, root.sliderTo)
                                                       : root.turns ? root.sliderTurns * 360 + value : value
                        root.sliderStart = root.liveValue
                        root.offsetDrag = root.animated && (EditorState.keyboardModifiers() & Qt.AltModifier) !== 0
                        EditorState.showKeyframeGraphProperty(root.propDef.key)
                        EditorState.beginPreviewDrag(qsTr("Edit %1").arg(root.propDef.label))
                    } else {
                        EditorState.commitPreviewDrag()
                        root.offsetDrag = false
                        root.editing = false
                    }
                }
            }

            // Whole turns of a rotation, edited like the readout: drag to step, click to type.
            Item {
                id: turnsBox
                visible: root.turns
                width: Math.max(root.compactRow ? 36 : 40,
                                turnsText.implicitWidth + (root.compactRow ? Theme.spacingSm : Theme.spacingMd) * 2)
                height: readoutBox.height
                anchors.verticalCenter: parent.verticalCenter

                property bool typing: false

                function startTyping() {
                    turnsField.text = String(Manip.rotationTurns(root.currentValue))
                    typing = true
                    turnsField.forceActiveFocus()
                    turnsField.selectAll()
                }

                function finishTyping(apply) {
                    if (!typing)
                        return
                    typing = false
                    const n = parseInt(turnsField.text, 10)
                    if (apply && !isNaN(n))
                        root.setTurns(n)
                }

                Rectangle {
                    anchors.fill: parent
                    visible: !turnsBox.typing
                    radius: Theme.c.propertyKeyframeRow.radius
                    color: turnsArea.scrubbing ? Theme.c.propertyKeyframeRow.backgroundHover : "transparent"
                }

                Text {
                    id: turnsText
                    anchors.right: parent.right
                    anchors.rightMargin: root.compactRow ? Theme.spacingSm : Theme.spacingMd
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !turnsBox.typing
                    text: root.shownTurns + "×"
                    color: root.shownTurns !== 0 ? Theme.c.propertyKeyframeRow.foreground
                                                 : Theme.c.propertyKeyframeRow.foregroundMuted
                    font.family: root.phoneLayout ? Theme.fontFamily : Theme.monoFontFamily
                    font.pixelSize: Theme.fontSizeSm
                }

                ThemedTextField {
                    id: turnsField
                    anchors.fill: parent
                    visible: turnsBox.typing
                    implicitHeight: Theme.controlHeightSm
                    topPadding: 0
                    bottomPadding: 0
                    leftPadding: Theme.spacingSm
                    rightPadding: Theme.spacingSm
                    horizontalAlignment: TextInput.AlignRight
                    verticalAlignment: TextInput.AlignVCenter
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    validator: IntValidator {}
                    onAccepted: turnsBox.finishTyping(true)
                    onActiveFocusChanged: if (!activeFocus)
                        turnsBox.finishTyping(true)
                    Keys.onEscapePressed: turnsBox.finishTyping(false)
                    Keys.onUpPressed: text = String((parseInt(text, 10) || 0) + 1)
                    Keys.onDownPressed: text = String((parseInt(text, 10) || 0) - 1)
                }

                ScrubArea {
                    id: turnsArea
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: valueSlider.enabled
                    editing: turnsBox.typing
                    onScrubStarted: root.beginScrub()
                    // A turn per 20 px: whole turns only, so the angle within the turn holds.
                    onScrubbed: steps => {
                        root.liveValue = root.scrubStart + Math.round(steps / 20) * 360
                        EditorState.previewSetClipKeyframe(EditorState.selectedTrack, EditorState.selectedClip,
                                                           root.propDef.key, EditorState.playheadSeconds,
                                                           root.liveValue)
                    }
                    onScrubFinished: root.endScrub()
                    onActivated: turnsBox.startTyping()
                }

                // ScrubArea lets touch presses through; a tap types the count.
                TapHandler {
                    acceptedDevices: PointerDevice.TouchScreen
                    enabled: valueSlider.enabled && !turnsBox.typing
                    onTapped: turnsBox.startTyping()
                }

                ThemedToolTip {
                    text: qsTr("Whole turns: drag to add or remove turns, click to type a count")
                    visible: turnsArea.containsMouse && !turnsBox.typing && !turnsArea.scrubbing
                }
            }

            // The readout scrubs like a number field: drag to adjust, click to type an exact
            // value in place (a slider cannot land on one). Enter or clicking away commits,
            // Escape discards.
            Item {
                id: readoutBox
                parent: root.phoneLayout && !root.compactRow ? headerReadout : sliderRow
                // The dB readout's width swings with the value ("0.0 dB (100%)" vs "-∞ dB
                // (0%)"), and the slider is sized off this — so hold a floor wide enough for
                // the longest form, or the track resizes under the thumb mid-drag.
                width: Math.max(root.decibels && !root.compactRow ? 112 : (root.compactRow ? 52 : 48),
                                readout.implicitWidth + (root.compactRow ? Theme.spacingSm : Theme.spacingMd) * 2)
                height: root.compactRow ? Theme.androidControlHeight
                                        : (root.phoneLayout ? readout.implicitHeight + Theme.spacingMd : Theme.controlHeightSm)
                anchors.verticalCenter: parent.verticalCenter

                property bool typing: false

                function startTyping() {
                    editField.text = root.formatValue(root.currentValue)
                    typing = true
                    editField.forceActiveFocus()
                    editField.selectAll()
                }

                function finishTyping(apply) {
                    if (!typing)
                        return
                    typing = false
                    if (apply) {
                        const v = root.parseInput(editField.text)
                        if (!isNaN(v))
                            root.commitValue(root.limitValue(v))
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    visible: !readoutBox.typing
                    radius: Theme.c.propertyKeyframeRow.radius
                    color: readoutArea.scrubbing
                           ? Theme.c.propertyKeyframeRow.backgroundHover : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
                    }
                }

                Text {
                    id: readout
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.spacingMd
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !readoutBox.typing
                    horizontalAlignment: Text.AlignRight
                    text: root.sliderReadout(root.displayedValue)
                    color: Theme.c.propertyKeyframeRow.foreground
                    font.family: root.phoneLayout ? Theme.fontFamily : Theme.monoFontFamily
                    font.pixelSize: Theme.fontSizeSm
                }

                ThemedTextField {
                    id: editField
                    anchors.fill: parent
                    visible: readoutBox.typing
                    implicitHeight: Theme.controlHeightSm
                    topPadding: 0
                    bottomPadding: 0
                    leftPadding: Theme.spacingMd
                    rightPadding: Theme.spacingMd
                    horizontalAlignment: TextInput.AlignRight
                    verticalAlignment: TextInput.AlignVCenter
                    onAccepted: readoutBox.finishTyping(true)
                    onActiveFocusChanged: if (!activeFocus)
                        readoutBox.finishTyping(true)
                    Keys.onEscapePressed: readoutBox.finishTyping(false)
                    Keys.onUpPressed: event => root.nudge(editField, event.modifiers & Qt.ShiftModifier ? 10 : 1)
                    Keys.onDownPressed: event => root.nudge(editField, event.modifiers & Qt.ShiftModifier ? -10 : -1)
                }

                ScrubArea {
                    id: readoutArea
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: valueSlider.enabled
                    editing: readoutBox.typing
                    onScrubStarted: root.beginScrub()
                    onScrubbed: steps => root.scrubTo(steps)
                    onScrubFinished: root.endScrub()
                    onActivated: readoutBox.startTyping()
                    onWheelStepped: steps => root.nudge(editField, steps)
                }

                ThemedToolTip {
                    text: qsTr("Drag to adjust, click to type an exact %1").arg(root.propDef.label.toLowerCase())
                    visible: readoutArea.containsMouse && !readoutBox.typing && !readoutArea.scrubbing
                }
            }
        }

        IconButton {
            id: compactReset
            visible: root.compactRow && root.resetGroup !== ""
            width: visible ? implicitWidth : 0
            anchors.verticalCenter: parent.verticalCenter
            buttonSize: Theme.androidIconButtonVisual
            iconSize: Theme.iconSizeBase
            glyph: Theme.icons.reset
            Accessible.name: qsTr("Reset %1").arg(root.propDef.label.toLowerCase())
            onClicked: EditorState.resetClipTransformGroup(
                           EditorState.selectedTrack, EditorState.selectedClip, root.resetGroup)
        }

        Row {
            id: compactExtra
            visible: root.compactRow
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
