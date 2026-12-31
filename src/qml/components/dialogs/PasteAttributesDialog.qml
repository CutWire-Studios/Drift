import QtQuick
import QtQuick.Controls.Basic
import Drift

// Dialog allowing the user to select which attributes from the copied clip
// (transform/motion, speed, volume, video/audio effects, transitions)
// are pasted onto the selected clips in a single undo step.
ThemedDialog {
    id: root

    title: qsTr("Paste Attributes")
    preferredWidth: Theme.dialogWidthMd
    acceptText: qsTr("Paste")
    rejectText: qsTr("Cancel")

    property clipboardAttributes clipAttrs
    property bool pasteTransform: true
    property bool pasteSpeed: false
    property bool pasteVolume: false
    property bool pasteSpatial: false
    property bool pasteEffects: true
    property bool pasteAudioEffects: false
    property bool pasteTransitions: false
    property bool replaceEffects: false

    readonly property bool hasAnySelected: pasteTransform || pasteSpeed || pasteVolume
                                           || pasteSpatial
                                           || pasteEffects || pasteAudioEffects || pasteTransitions

    showAccept: hasAnySelected

    function openDialog() {
        clipAttrs = EditorState.clipboardAttributes()
        if (!clipAttrs.hasClip)
            return

        pasteTransform = (clipAttrs.hasTransform !== false)
        pasteSpeed = (clipAttrs.hasSpeed === true)
        pasteVolume = false
        pasteSpatial = (clipAttrs.hasSpatial === true)
        pasteEffects = (clipAttrs.hasEffects === true)
        pasteAudioEffects = (clipAttrs.hasAudioEffects === true)
        pasteTransitions = (clipAttrs.hasTransitions === true)
        replaceEffects = false

        open()
    }

    function selectAll() {
        if (clipAttrs.hasTransform !== false)
            pasteTransform = true
        if (clipAttrs.hasSpeed !== false)
            pasteSpeed = true
        if (clipAttrs.isAudioOrVideo !== false)
            pasteVolume = true
        if (clipAttrs.hasSpatial === true)
            pasteSpatial = true
        if (clipAttrs.hasEffects === true)
            pasteEffects = true
        if (clipAttrs.hasAudioEffects === true)
            pasteAudioEffects = true
        if (clipAttrs.hasTransitions === true)
            pasteTransitions = true
    }

    function selectNone() {
        pasteTransform = false
        pasteSpeed = false
        pasteVolume = false
        pasteSpatial = false
        pasteEffects = false
        pasteAudioEffects = false
        pasteTransitions = false
    }

    onAccepted: {
        EditorState.pasteAttributes({
            "transform": root.pasteTransform,
            "speed": root.pasteSpeed,
            "volume": root.pasteVolume,
            "spatial": root.pasteSpatial,
            "effects": root.pasteEffects,
            "audioEffects": root.pasteAudioEffects,
            "transitions": root.pasteTransitions,
            "replaceEffects": root.replaceEffects
        })
    }

    contentItem: Column {
        width: parent ? parent.width : Theme.dialogWidthMd
        spacing: Theme.spacingLg

        // Context header
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            color: Theme.c.pasteAttributesDialog.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSm
            text: {
                const name = root.clipAttrs.clipName || qsTr("Clip")
                const targets = root.clipAttrs.targetClipCount || 1
                return qsTr("Pasting from “%1” onto %n selected clip(s):", "", targets).arg(name)
            }
        }

        PasteAttributesVideoSection { dialog: root }

        PasteAttributesAudioSection { dialog: root }

        PasteAttributesTransitionsSection { dialog: root }

        // Options separator
        Rectangle {
            width: parent.width
            height: Theme.c.pasteAttributesDialog.borderWidth
            color: Theme.c.pasteAttributesDialog.divider
        }

        // Effect Options
        ThemedCheckBox {
            width: parent.width
            text: qsTr("Replace existing effects (instead of appending)")
            checked: root.replaceEffects
            enabled: root.pasteEffects || root.pasteAudioEffects
            onToggled: root.replaceEffects = checked
        }

        // Quick selection buttons
        Row {
            spacing: Theme.spacingMd
            anchors.right: parent.right

            ThemedButton {
                variant: "ghost"
                text: qsTr("Select All")
                onClicked: root.selectAll()
            }

            ThemedButton {
                variant: "ghost"
                text: qsTr("Select None")
                onClicked: root.selectNone()
            }
        }
    }
}
