import QtQuick
import Drift

// One value of a clip's 3D sound: the keyframe diamond, then a slider with a typed readout and a
// reset. The diamond of the position values is shared (one key writes x, y and z), so those rows
// all name the "position" key kind. Drags are one undo step, as the pan slider's are.
Item {
    id: root

    // The value's name in EditorState.setClipSpatialValue: direction, height, distance, width, roomSend.
    required property string propKey
    // What the diamond keys: "position", "width" or "roomSend".
    required property string keyKind
    required property string label
    required property real value
    required property real minimum
    required property real maximum
    required property real defaultValue
    property bool logScale: false
    // The readout and the typed value are `value * displayFactor`, followed by `unit`.
    property real displayFactor: 1
    property string unit: ""
    property int decimals: 1
    property real editStep: 1
    property var keyframeList: []
    property var keyProps: []
    property bool lockWhilePlaying: false

    readonly property real keyButtonSize: Theme.touchInput ? (Theme.phone ? Theme.androidIconButtonVisual
                                                                          : Theme.androidMinTouchTarget) : 24

    function sliderPosition(v: real): real {
        return logScale ? EditorState.logSliderPosition(v, minimum, maximum) : v
    }
    function sliderValue(position: real): real {
        return logScale ? EditorState.logSliderValue(position, minimum, maximum) : position
    }
    function readout(v: real): string {
        const shown = Number(v * displayFactor).toFixed(decimals)
        return unit.length > 0 ? shown + " " + unit : shown
    }

    implicitHeight: slider.implicitHeight
    height: implicitHeight
    width: parent ? parent.width : implicitWidth

    ChannelKeyButton {
        id: keyButton
        width: root.keyButtonSize
        height: root.keyButtonSize
        y: Theme.phone ? (root.height - height) / 2
                       : (slider.implicitHeight - Theme.androidControlHeight - height) / 2
        keyframeList: root.keyframeList
        keyProps: root.keyProps
        label: root.label
        onAddRequested: EditorState.toggleClipSpatialKey(EditorState.selectedTrack, EditorState.selectedClip, root.keyKind)
        onRemoveRequested: EditorState.toggleClipSpatialKey(EditorState.selectedTrack, EditorState.selectedClip, root.keyKind)
    }

    AndroidSliderRow {
        id: slider
        x: keyButton.width + Theme.spacingXs
        width: root.width - x
        label: root.label
        value: root.sliderPosition(root.value)
        from: root.logScale ? 0 : root.minimum
        to: root.logScale ? 1 : root.maximum
        valueText: root.readout(root.value)
        lockWhilePlaying: root.lockWhilePlaying
        resettable: true
        resetEnabled: Math.abs(root.value - root.defaultValue) > Math.pow(10, -root.decimals) / 2 / root.displayFactor
        valueEditable: true
        editValue: root.value * root.displayFactor
        editFrom: root.minimum * root.displayFactor
        editTo: root.maximum * root.displayFactor
        editDecimals: root.decimals
        editStep: root.editStep
        editUnit: root.unit
        onMoved: v => EditorState.previewSetClipSpatialValue(
                     EditorState.selectedTrack, EditorState.selectedClip, root.propKey, root.sliderValue(v))
        onDragBegan: EditorState.beginPreviewDrag(qsTr("3D sound changed"))
        onDragEnded: EditorState.commitPreviewDrag()
        onResetRequested: EditorState.setClipSpatialValue(
                              EditorState.selectedTrack, EditorState.selectedClip, root.propKey, root.defaultValue)
        onValueEdited: v => EditorState.setClipSpatialValue(
                           EditorState.selectedTrack, EditorState.selectedClip, root.propKey, v / root.displayFactor)
    }
}
