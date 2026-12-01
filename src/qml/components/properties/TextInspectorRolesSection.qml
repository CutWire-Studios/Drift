import QtQuick
import Drift

CollapsibleSection {
    id: root
    property var inspector
    property int role: 2
    readonly property var roleLabels: [qsTr("Active"), qsTr("Emphasis 1"), qsTr("Emphasis 2"), qsTr("Emphasis 3")]
    readonly property var roleStyles: {
        void inspector.clipDataRevision
        return inspector.hasTextStyle
                ? EditorState.textRoleStyles(EditorState.selectedTrack, EditorState.selectedClip) : []
    }
    readonly property var r: roleStyles.length > root.role ? roleStyles[root.role] : ({
        "colorEnabled": false, "color": "#ffffffff", "scale": 1, "weight": 0, "italic": -1,
        "fontFamily": "", "strokeEnabled": false, "strokeColor": "#ff000000", "strokeWidth": 0,
        "highlight": { "enabled": false, "color": "#ffe62828", "padding": 6, "radius": 4, "tweenMs": 0 },
        "underline": { "enabled": false, "color": "#ffffffff", "width": 3, "offset": 4, "sweep": false },
        "emphasisAnimation": ""
    })
    readonly property var animPresets: EditorState.textAnimationPresets("in").filter(p => !p.shader)
    readonly property var animIds: [""].concat(animPresets.map(p => p.id))

    function setRole(patch) {
        EditorState.setTextRoleKey(EditorState.selectedTrack, EditorState.selectedClip, root.role, patch)
    }
    function previewRole(patch) {
        EditorState.previewSetTextRoleKey(EditorState.selectedTrack, EditorState.selectedClip, root.role, patch)
    }
    function nested(group, key, value) {
        const inner = {}
        inner[key] = value
        const patch = {}
        patch[group] = inner
        return patch
    }

    width: parent.width
    title: qsTr("Word roles")
    tooltip: qsTr("Choose how each word role looks: the spoken word and the emphasis levels")
    expanded: false
    visible: inspector.hasTextStyle

    component RoleNumber: Column {
        id: num
        property string label
        property real value
        property real from: 0
        property real to: 100
        property real step: 1
        property int decimals: 0
        property string unit: ""
        signal edited(real value)
        width: (parent.width - 8) / 2
        spacing: 4
        Text {
            text: num.label
            color: Theme.c.textInspectorRolesSection.foregroundMuted
            font.pixelSize: Theme.fontSizeXs
            font.family: Theme.fontFamily
        }
        ThemedNumberField {
            id: field
            width: parent.width
            from: num.from
            to: num.to
            step: num.step
            decimals: num.decimals
            unit: num.unit
            onEdited: v => num.edited(v)
            Binding on value {
                value: num.value
                when: !field.activeFocus
            }
        }
    }

    component RoleLabel: Text {
        color: Theme.c.textInspectorRolesSection.foregroundMuted
        font.pixelSize: Theme.fontSizeXs
        font.family: Theme.fontFamily
    }

    Text {
        visible: inspector.textStyle.accent.rule !== "karaoke"
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Active only shows when the word rule is Spoken word (karaoke).")
        color: Theme.c.textInspectorRolesSection.foregroundMuted
        font.pixelSize: Theme.fontSizeXs
        font.family: Theme.fontFamily
    }

    Row {
        width: parent.width
        spacing: Theme.spacingSm

        Repeater {
            model: root.roleLabels
            delegate: ThemedToggleButton {
                required property int index
                required property string modelData
                width: Math.floor((parent.width - parent.spacing * 3) / 4)
                text: modelData
                checked: root.role === index + 1
                onClicked: root.role = index + 1
            }
        }
    }

    CollapsibleSection {
        width: parent.width
        title: qsTr("Colour")
        collapsible: false
        showSeparator: false
        showSwitch: true
        switchChecked: root.r.colorEnabled
        onSwitchToggled: on => root.setRole({ "colorEnabled": on })

        ColorSwatchField {
            hex: root.r.color
            tooltip: qsTr("Choose role colour")
            livePreview: true
            onPreviewed: value => root.previewRole({ "color": value })
            onEdited: value => root.setRole({ "color": value })
        }
    }

    Row {
        width: parent.width
        spacing: 8

        RoleNumber {
            label: qsTr("Scale")
            value: root.r.scale * 100
            from: 25
            to: 400
            step: 5
            unit: "%"
            onEdited: v => root.setRole({ "scale": v / 100 })
        }

        Column {
            width: (parent.width - 8) / 2
            spacing: 4
            RoleLabel { text: qsTr("Weight") }
            Row {
                visible: !!inspector.variableWeight
                width: parent.width
                spacing: 4
                ThemedNumberField {
                    id: roleWeightField
                    width: parent.width - (resetWeight.visible ? resetWeight.width + parent.spacing : 0)
                    from: inspector.variableWeight ? inspector.variableWeight.min : 1
                    to: inspector.variableWeight ? inspector.variableWeight.max : 1000
                    step: 1
                    onEdited: v => root.setRole({ "weight": Math.round(v) })
                    Binding on value {
                        value: root.r.weight > 0 ? root.r.weight : Number(inspector.textStyle.fontWeight)
                        when: !roleWeightField.activeFocus
                    }
                }
                IconButton {
                    id: resetWeight
                    visible: root.r.weight > 0
                    glyph: Theme.icons.x
                    variant: "ghost"
                    buttonSize: 24
                    iconSize: 12
                    tooltip: qsTr("Same as text")
                    onClicked: root.setRole({ "weight": 0 })
                }
            }
            ThemedSlider {
                visible: !!inspector.variableWeight
                id: roleWeightSlider
                width: parent.width
                from: inspector.variableWeight ? inspector.variableWeight.min : 1
                to: inspector.variableWeight ? inspector.variableWeight.max : 1000
                stepSize: 1
                valueFormatter: function (v) { return String(Math.round(v)) }
                Binding on value {
                    when: !roleWeightSlider.pressed
                    value: root.r.weight > 0 ? root.r.weight : Number(inspector.textStyle.fontWeight)
                }
                onMoved: root.setRole({ "weight": Math.round(value) })
            }
            ThemedComboBox {
                visible: !inspector.variableWeight
                width: parent.width
                model: [qsTr("Same as text")].concat(inspector.availableWeights.map(
                                                        w => inspector.weightLabels[w] || String(w)))
                currentIndex: Math.max(0, inspector.availableWeights.indexOf(root.r.weight) + 1)
                onActivated: root.setRole({ "weight": currentIndex === 0 ? 0 : inspector.availableWeights[currentIndex - 1] })
            }
        }
    }

    Column {
        width: parent.width
        spacing: 4
        RoleLabel { text: qsTr("Italic") }
        ThemedComboBox {
            width: parent.width
            model: [qsTr("Same as text"), qsTr("Off"), qsTr("On")]
            currentIndex: root.r.italic + 1
            onActivated: root.setRole({ "italic": currentIndex - 1 })
        }
    }

    Column {
        width: parent.width
        spacing: 4
        RoleLabel { text: qsTr("Font") }
        FontPicker {
            width: parent.width
            family: root.r.fontFamily || inspector.textStyle.fontFamily
            onFamilyPicked: family => root.setRole({ "fontFamily": family })
        }
        ThemedToggleButton {
            visible: root.r.fontFamily !== ""
            text: qsTr("Use the text's font")
            onClicked: root.setRole({ "fontFamily": "" })
        }
    }

    CollapsibleSection {
        width: parent.width
        title: qsTr("Outline")
        collapsible: false
        showSeparator: false
        showSwitch: true
        switchChecked: root.r.strokeEnabled
        onSwitchToggled: on => root.setRole({ "strokeEnabled": on })

        ColorSwatchField {
            hex: root.r.strokeColor
            tooltip: qsTr("Choose role outline colour")
            livePreview: true
            onPreviewed: value => root.previewRole({ "strokeColor": value })
            onEdited: value => root.setRole({ "strokeColor": value })
        }
        RoleNumber {
            label: qsTr("Width")
            value: root.r.strokeWidth
            to: 100
            step: 0.5
            decimals: 1
            unit: "px"
            onEdited: v => root.setRole({ "strokeWidth": v })
        }
    }

    CollapsibleSection {
        width: parent.width
        title: qsTr("Pill")
        collapsible: false
        showSeparator: false
        showSwitch: true
        switchChecked: root.r.highlight.enabled
        onSwitchToggled: on => root.setRole(root.nested("highlight", "enabled", on))

        ColorSwatchField {
            hex: root.r.highlight.color
            tooltip: qsTr("Choose role pill colour")
            livePreview: true
            onPreviewed: value => root.previewRole(root.nested("highlight", "color", value))
            onEdited: value => root.setRole(root.nested("highlight", "color", value))
        }
        Row {
            width: parent.width
            spacing: 8
            RoleNumber {
                label: qsTr("Padding")
                value: root.r.highlight.padding
                to: 100
                step: 0.5
                decimals: 1
                unit: "px"
                onEdited: v => root.setRole(root.nested("highlight", "padding", v))
            }
            RoleNumber {
                label: qsTr("Radius")
                value: root.r.highlight.radius
                to: 100
                step: 0.5
                decimals: 1
                unit: "px"
                onEdited: v => root.setRole(root.nested("highlight", "radius", v))
            }
        }
        RoleNumber {
            label: qsTr("Glide")
            value: root.r.highlight.tweenMs || 0
            to: 2000
            step: 10
            unit: "ms"
            visible: root.role === 1
            onEdited: v => root.setRole(root.nested("highlight", "tweenMs", v))
        }
    }

    CollapsibleSection {
        width: parent.width
        title: qsTr("Underline")
        collapsible: false
        showSeparator: false
        showSwitch: true
        switchChecked: root.r.underline.enabled
        onSwitchToggled: on => root.setRole(root.nested("underline", "enabled", on))

        ColorSwatchField {
            hex: root.r.underline.color
            tooltip: qsTr("Choose role underline colour")
            livePreview: true
            onPreviewed: value => root.previewRole(root.nested("underline", "color", value))
            onEdited: value => root.setRole(root.nested("underline", "color", value))
        }
        Row {
            width: parent.width
            spacing: 8
            RoleNumber {
                label: qsTr("Width")
                value: root.r.underline.width
                to: 100
                step: 0.5
                decimals: 1
                unit: "px"
                onEdited: v => root.setRole(root.nested("underline", "width", v))
            }
            RoleNumber {
                label: qsTr("Offset")
                value: root.r.underline.offset
                from: -100
                to: 100
                step: 0.5
                decimals: 1
                unit: "px"
                onEdited: v => root.setRole(root.nested("underline", "offset", v))
            }
        }
        Row {
            width: parent.width
            spacing: 8
            ThemedSwitch {
                checked: root.r.underline.sweep
                onToggled: root.setRole(root.nested("underline", "sweep", checked))
            }
            RoleLabel {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Sweep across the word")
            }
        }
    }

    Column {
        width: parent.width
        spacing: 4
        RoleLabel { text: qsTr("Animation") }
        ThemedComboBox {
            width: parent.width
            model: [qsTr("None")].concat(root.animPresets.map(p => p.label))
            currentIndex: Math.max(0, root.animIds.indexOf(root.r.emphasisAnimation))
            onActivated: root.setRole({ "emphasisAnimation": root.animIds[currentIndex] })
        }
    }
}
