import QtQuick
import QtQuick.Controls.Basic
import Drift
// Customize page of the caption gallery: grouped sections that edit the selected subtitle clip's
// style live. "Save as style" keeps the result under Mine.
Item {
    id: root

    property bool active: false
    property string styleLabel: ""
    property int trackIndex: -1
    property int clipIndex: -1
    signal closeRequested()

    property int revision: 0
    readonly property var values: {
        void root.revision
        void EditorState.tracksRevision
        return root.active ? EditorState.captions.customization(root.trackIndex, root.clipIndex) : ({})
    }
    readonly property var chunkingIds: ["cues", "page", "accumulate", "singleWord", "karaokeLine"]
    readonly property var chunkingLabels: [qsTr("As transcribed"), qsTr("Page"), qsTr("Words build up"),
                                           qsTr("One word at a time"), qsTr("Karaoke line")]
    readonly property var caseIds: ["none", "upper", "lower", "title"]
    readonly property var caseLabels: [qsTr("As typed"), qsTr("UPPERCASE"), qsTr("lowercase"), qsTr("Title Case")]
    readonly property var emojiIds: ["off", "above", "inline"]
    readonly property var emojiLabels: [qsTr("Off"), qsTr("Above the line"), qsTr("Inline")]
    readonly property var animationPresets: [{ id: "", label: qsTr("None") }].concat(EditorState.textAnimationPresets("in").filter(p => !p.shader))

    function set(key, value) {
        const patch = {}
        patch[key] = value
        EditorState.captions.setCustomization(root.trackIndex, root.clipIndex, patch)
        root.revision++
    }

    function rerunEmphasis() {
        EditorState.captions.runEmphasis(root.trackIndex, root.clipIndex, -1, -1, root.values.emoji !== "off")
    }

    function animationIndex(id) {
        for (let i = 0; i < root.animationPresets.length; ++i) {
            if (root.animationPresets[i].id === id)
                return i
        }
        return 0
    }

    Connections {
        target: EditorState.captions
        function onAppliedChanged() { root.revision++ }
    }

    component FieldLabel: Text {
        color: Theme.c.textInspectorAccentSection.foregroundMuted
        font.pixelSize: Theme.fontSizeXs
        font.family: Theme.fontFamily
    }

    component ColourRow: Row {
        id: colourRow
        property string label: ""
        property string hex: ""
        property bool optional: false
        signal picked(string value)
        width: parent.width
        spacing: Theme.spacingMd
        FieldLabel {
            width: 96
            anchors.verticalCenter: parent.verticalCenter
            text: colourRow.label
        }
        ColorSwatchField {
            anchors.verticalCenter: parent.verticalCenter
            hex: colourRow.hex.length > 0 ? colourRow.hex : "#00000000"
            onEdited: value => colourRow.picked(value)
        }
    }

    component NumberRow: Row {
        id: numberRow
        property string label: ""
        property alias value: field.value
        property alias from: field.from
        property alias to: field.to
        property alias step: field.step
        property alias unit: field.unit
        signal picked(real value)
        width: parent.width
        spacing: Theme.spacingMd
        FieldLabel {
            width: 96
            anchors.verticalCenter: parent.verticalCenter
            text: numberRow.label
        }
        ThemedNumberField {
            id: field
            width: 110
            decimals: 0
            onEdited: v => numberRow.picked(v)
        }
    }

    component ChoiceRow: Row {
        id: choiceRow
        property string label: ""
        property alias model: box.model
        property alias currentIndex: box.currentIndex
        signal chosen(int index)
        width: parent.width
        spacing: Theme.spacingMd
        FieldLabel {
            width: 96
            anchors.verticalCenter: parent.verticalCenter
            text: choiceRow.label
        }
        ThemedComboBox {
            id: box
            width: parent.width - 96 - Theme.spacingMd
            onActivated: choiceRow.chosen(currentIndex)
        }
    }

    component SwitchRow: Row {
        id: switchRow
        property string label: ""
        property alias checked: toggle.checked
        signal toggled(bool on)
        width: parent.width
        spacing: Theme.spacingMd
        FieldLabel {
            width: parent.width - toggle.width - Theme.spacingMd
            anchors.verticalCenter: parent.verticalCenter
            text: switchRow.label
            wrapMode: Text.WordWrap
        }
        ThemedSwitch {
            id: toggle
            anchors.verticalCenter: parent.verticalCenter
            onToggled: switchRow.toggled(checked)
        }
    }

    Item {
        id: header
        width: parent.width
        height: Theme.controlHeight + Theme.spacingLg

        IconButton {
            id: backButton
            anchors.left: parent.left
            anchors.leftMargin: Theme.pagePadding
            anchors.verticalCenter: parent.verticalCenter
            glyph: Theme.icons.chevronLeft
            variant: "ghost"
            tooltip: qsTr("Back to styles")
            onClicked: root.closeRequested()
        }

        ThemedLabel {
            anchors.left: backButton.right
            anchors.leftMargin: Theme.spacingSm
            anchors.right: saveButton.left
            anchors.rightMargin: Theme.spacingSm
            anchors.verticalCenter: parent.verticalCenter
            tone: "default"
            size: "sm"
            elide: Text.ElideRight
            text: qsTr("Customize %1").arg(root.styleLabel)
        }

        ThemedButton {
            id: saveButton
            anchors.right: parent.right
            anchors.rightMargin: Theme.pagePadding
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Save as style")
            variant: "secondary"
            onClicked: saveDialog.openWith(qsTr("Save caption style"), root.styleLabel)
        }
    }

    Flickable {
        y: header.height
        width: parent.width
        height: parent.height - y
        contentWidth: width
        contentHeight: sections.height + Theme.spacing3xl
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        Column {
            id: sections
            x: Theme.pagePadding
            width: parent.width - Theme.pagePadding * 2
            spacing: Theme.spacingMd

            CollapsibleSection {
                width: parent.width
                title: qsTr("Colours")
                ColourRow { label: qsTr("Text"); hex: root.values.textColor || ""; onPicked: v => root.set("textColor", v) }
                ColourRow { label: qsTr("Active word"); hex: root.values.activeColor || ""; onPicked: v => root.set("activeColor", v) }
                SwitchRow {
                    label: qsTr("Active word background")
                    checked: !!root.values.activeBgEnabled
                    onToggled: on => root.set("activeBgEnabled", on)
                }
                ColourRow {
                    visible: !!root.values.activeBgEnabled
                    label: qsTr("Background")
                    hex: root.values.activeBg || ""
                    onPicked: v => root.set("activeBg", v)
                }
                ColourRow { label: qsTr("Emphasis 1"); hex: root.values.emphasis1 || ""; onPicked: v => root.set("emphasis1", v) }
                ColourRow { label: qsTr("Emphasis 2"); hex: root.values.emphasis2 || ""; onPicked: v => root.set("emphasis2", v) }
                ColourRow { label: qsTr("Emphasis 3"); hex: root.values.emphasis3 || ""; onPicked: v => root.set("emphasis3", v) }
            }

            CollapsibleSection {
                width: parent.width
                title: qsTr("Words and lines")
                ChoiceRow {
                    label: qsTr("Paging")
                    model: root.chunkingLabels
                    currentIndex: Math.max(0, root.chunkingIds.indexOf(root.values.chunking))
                    onChosen: index => root.set("chunking", root.chunkingIds[index])
                }
                NumberRow { label: qsTr("Words per line"); from: 0; to: 32; value: root.values.wordsPerLine || 0; onPicked: v => root.set("wordsPerLine", v) }
                NumberRow { label: qsTr("Lines per page"); from: 1; to: 8; value: root.values.linesPerPage || 1; onPicked: v => root.set("linesPerPage", v) }
                NumberRow { label: qsTr("Max characters"); from: 1; to: 200; value: root.values.maxChars || 42; onPicked: v => root.set("maxChars", v) }
                ChoiceRow {
                    label: qsTr("Letter case")
                    model: root.caseLabels
                    currentIndex: Math.max(0, root.caseIds.indexOf(root.values.caseOverride))
                    onChosen: index => root.set("caseOverride", root.caseIds[index])
                }
                SwitchRow {
                    label: qsTr("Hide punctuation")
                    checked: !!root.values.hidePunctuation
                    onToggled: on => root.set("hidePunctuation", on)
                }
            }

            CollapsibleSection {
                width: parent.width
                title: qsTr("Font")
                FontPicker {
                    width: parent.width
                    family: root.values.fontFamily || ""
                    onFamilyPicked: family => root.set("fontFamily", family)
                }
                NumberRow { label: qsTr("Size"); from: 8; to: 800; unit: "px"; value: root.values.pixelSize || 64; onPicked: v => root.set("pixelSize", v) }
                NumberRow {
                    readonly property var axis: {
                        const info = EditorState.fontVariableWeight(root.values.fontFamily || "")
                        return info && info.min !== undefined ? info : null
                    }
                    label: qsTr("Weight")
                    from: axis ? axis.min : 100
                    to: axis ? axis.max : 900
                    step: axis ? 1 : 100
                    value: root.values.fontWeight || 700
                    onPicked: v => root.set("fontWeight", v)
                }
            }

            CollapsibleSection {
                width: parent.width
                title: qsTr("Animation")
                expanded: false
                ChoiceRow {
                    label: qsTr("Entrance")
                    model: root.animationPresets.map(p => p.label)
                    currentIndex: root.animationIndex(root.values.animationIn || "")
                    onChosen: index => root.set("animationIn", root.animationPresets[index].id)
                }
            }

            CollapsibleSection {
                width: parent.width
                title: qsTr("Emphasis and emoji")
                expanded: false
                ChoiceRow {
                    label: qsTr("Emoji")
                    model: root.emojiLabels
                    currentIndex: Math.max(0, root.emojiIds.indexOf(root.values.emoji))
                    onChosen: index => root.set("emoji", root.emojiIds[index])
                }
                SwitchRow {
                    label: qsTr("Automatic emphasis")
                    checked: !!root.values.autoEmphasis
                    onToggled: on => {
                        root.set("autoEmphasis", on)
                        if (on)
                            root.rerunEmphasis()
                    }
                }
                ThemedButton {
                    width: parent.width
                    text: qsTr("Re-run emphasis")
                    variant: "secondary"
                    onClicked: {
                        root.rerunEmphasis()
                        Toasts.success(qsTr("Emphasis updated. Words you set by hand were kept."))
                    }
                }
            }

            CollapsibleSection {
                width: parent.width
                title: qsTr("Position")
                expanded: false
                SwitchRow {
                    label: qsTr("Place captions vertically")
                    checked: (root.values.positionY === undefined ? -1 : root.values.positionY) >= 0
                    onToggled: on => root.set("positionY", on ? 0.75 : -1)
                }
                NumberRow {
                    visible: (root.values.positionY === undefined ? -1 : root.values.positionY) >= 0
                    label: qsTr("Height")
                    unit: "%"
                    from: 0
                    to: 100
                    value: Math.round((root.values.positionY || 0) * 100)
                    onPicked: v => root.set("positionY", v / 100)
                }
            }
        }
    }

    NameDialog {
        id: saveDialog
        onSubmitted: name => {
            if (EditorState.captions.saveCustomization(root.trackIndex, root.clipIndex, name).length > 0)
                Toasts.success(qsTr("Style saved under Mine."))
        }
    }
}
