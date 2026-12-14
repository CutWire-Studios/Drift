import QtQuick
import Drift

CollapsibleSection {
    id: root
    property var inspector
    property alias boxRadiusField: boxRadiusField
    property alias wordHighlightPaddingField: wordHighlightPaddingField
    property alias wordHighlightRadiusField: wordHighlightRadiusField
    property alias underlineWidthField: underlineWidthField
    property alias underlineOffsetField: underlineOffsetField
    width: parent.width
    title: qsTr("Decorations")
    tooltip: qsTr("Boxes and rules drawn around the text rather than on it")
    expanded: false

    CollapsibleSection {
        width: parent.width
        title: qsTr("Background")
        tooltip: qsTr("Draw a filled box behind the text")
        collapsible: false
        showSeparator: false
        showSwitch: true
        switchChecked: inspector.textStyle.boxEnabled
        switchTooltip: qsTr("Draw a filled box behind the text")
        onSwitchToggled: on => inspector.setTextStyleKey("boxEnabled", on)

        ColorSwatchField {
            hex: inspector.textStyle.boxColor
            tooltip: qsTr("Choose background colour")
            livePreview: true
            onPreviewed: value => inspector.previewTextStyleKey("boxColor", value)
            onEdited: value => inspector.setTextStyleKey("boxColor", value)
        }

        ThemedToggleButton {
            text: qsTr("Whole frame")
            checked: inspector.textStyle.boxFrame === true
            tooltip: qsTr("Make the background cover the clip's whole frame, not just the text. Pair it with a knockout fill to cut the text out of it")
            onClicked: inspector.setTextStyleKey("boxFrame", inspector.textStyle.boxFrame !== true)
        }

        Text {
            text: qsTr("Padding")
            HoverHandler { id: paddingHover }
            TapHandler {
                acceptedDevices: PointerDevice.TouchScreen
                onLongPressed: paddingTip.held = true
                onPressedChanged: if (!pressed) paddingTip.held = false
            }
            ThemedToolTip {
                id: paddingTip
                property bool held: false
                text: qsTr("Space between the text and the edge of its background box")
                visible: paddingHover.hovered || held
            }
            color: Theme.c.textInspectorDecorations.foregroundMuted
            font.pixelSize: Theme.fontSizeXs
            font.family: Theme.fontFamily
        }

        Grid {
            width: parent.width
            columns: 2
            spacing: 8

            Repeater {
                model: [
                    { key: "boxPaddingLeft", label: qsTr("Left") },
                    { key: "boxPaddingTop", label: qsTr("Top") },
                    { key: "boxPaddingRight", label: qsTr("Right") },
                    { key: "boxPaddingBottom", label: qsTr("Bottom") }
                ]
                delegate: Column {
                    id: side
                    required property var modelData
                    width: (parent.width - 8) / 2
                    spacing: 4

                    Text {
                        text: side.modelData.label
                        color: Theme.c.textInspectorDecorations.foregroundMuted
                        font.pixelSize: Theme.fontSizeXs
                        font.family: Theme.fontFamily
                    }

                    ThemedNumberField {
                        id: paddingField
                        width: parent.width
                        from: 0; to: 500; decimals: 1; step: 1; unit: "px"
                        Binding on value {
                            when: !paddingField.activeFocus
                            value: Number(root.inspector.textStyle[side.modelData.key])
                        }
                        onEdited: value => root.inspector.setTextStyleKey(side.modelData.key, value)
                    }
                }
            }
        }

        Column {
            width: parent.width
            spacing: 4

            Text {
                text: qsTr("Corner radius")
                HoverHandler { id: radiusHover }
                TapHandler {
                    acceptedDevices: PointerDevice.TouchScreen
                    onLongPressed: radiusTip.held = true
                    onPressedChanged: if (!pressed) radiusTip.held = false
                }
                ThemedToolTip {
                    id: radiusTip
                    property bool held: false
                    text: qsTr("Roundness of the background box corners")
                    visible: radiusHover.hovered || held
                }
                color: Theme.c.textInspectorDecorations.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }

            ThemedNumberField {
                id: boxRadiusField
                width: parent.width
                from: 0; to: 500; decimals: 1; step: 1; unit: "px"
                onEdited: value => root.inspector.setTextStyleKey("boxRadius", value)
            }
        }
    }

    CollapsibleSection {
        id: borderSection
        width: parent.width
        title: qsTr("Border")
        tooltip: qsTr("Draw a stroke around the background box")
        collapsible: false
        showSeparator: false
        showSwitch: true
        switchChecked: inspector.textStyle.boxBorder.enabled
        switchTooltip: qsTr("Draw a stroke around the background box")
        onSwitchToggled: on => inspector.setTextGroupKey("boxBorder", "enabled", on)

        readonly property var border: inspector.textStyle.boxBorder || ({})
        readonly property var paint: border.paint || ({})
        readonly property var blendModes: BlendModes.ids
        readonly property var blendLabels: BlendModes.labels
        readonly property var blendSections: BlendModes.sections
        readonly property var placements: ["center", "outside", "inside"]
        readonly property var placementLabels: [qsTr("Centre"), qsTr("Outside"), qsTr("Inside")]
        readonly property var joins: ["miter", "round", "bevel"]
        readonly property var joinLabels: [qsTr("Miter"), qsTr("Round"), qsTr("Bevel")]
        readonly property var dashes: ["solid", "dash", "dot", "dashdot"]
        readonly property var dashLabels: [qsTr("Solid"), qsTr("Dashed"), qsTr("Dotted"), qsTr("Dash-dot")]

        Text {
            width: parent.width
            visible: !inspector.textStyle.boxEnabled
            text: qsTr("Turn on Background to show its border")
            wrapMode: Text.Wrap
            color: Theme.c.textInspectorDecorations.foregroundMuted
            font.pixelSize: Theme.fontSizeXs
            font.family: Theme.fontFamily
        }

        ColorSwatchField {
            hex: borderSection.paint.color || "#ffffffff"
            tooltip: qsTr("Choose border colour")
            livePreview: true
            onPreviewed: value => inspector.previewTextGroupKey("boxBorder", "paint", { "kind": "solid", "color": value })
            onEdited: value => inspector.setTextGroupKey("boxBorder", "paint", { "kind": "solid", "color": value })
        }

        Row {
            width: parent.width
            spacing: 8
            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text { text: qsTr("Width"); color: Theme.c.textInspectorDecorations.foregroundMuted; font.pixelSize: Theme.fontSizeXs; font.family: Theme.fontFamily }
                ThemedNumberField {
                    id: borderWidthField
                    width: parent.width
                    from: 0; to: 100; decimals: 1; step: 1; unit: "px"
                    Binding on value { when: !borderWidthField.activeFocus; value: Number(borderSection.border.width) || 0 }
                    onEdited: v => inspector.setTextGroupKey("boxBorder", "width", v)
                }
            }
            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text { text: qsTr("Opacity"); color: Theme.c.textInspectorDecorations.foregroundMuted; font.pixelSize: Theme.fontSizeXs; font.family: Theme.fontFamily }
                ThemedNumberField {
                    id: borderOpacityField
                    width: parent.width
                    from: 0; to: 100; decimals: 0; step: 1; unit: "%"
                    Binding on value { when: !borderOpacityField.activeFocus; value: Number(borderSection.border.opacity) * 100 }
                    onEdited: v => inspector.setTextGroupKey("boxBorder", "opacity", v / 100)
                }
            }
        }

        Row {
            width: parent.width
            spacing: 8
            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text { text: qsTr("Placement"); color: Theme.c.textInspectorDecorations.foregroundMuted; font.pixelSize: Theme.fontSizeXs; font.family: Theme.fontFamily }
                ThemedComboBox {
                    width: parent.width
                    model: borderSection.placementLabels
                    currentIndex: Math.max(0, borderSection.placements.indexOf(borderSection.border.strokeAlign || "inside"))
                    onActivated: inspector.setTextGroupKey("boxBorder", "strokeAlign", borderSection.placements[currentIndex])
                }
            }
            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text { text: qsTr("Blend"); color: Theme.c.textInspectorDecorations.foregroundMuted; font.pixelSize: Theme.fontSizeXs; font.family: Theme.fontFamily }
                ThemedComboBox {
                    width: parent.width
                    model: borderSection.blendLabels
                    sections: borderSection.blendSections
                    currentIndex: Math.max(0, borderSection.blendModes.indexOf(borderSection.border.blend || "normal"))
                    onActivated: inspector.setTextGroupKey("boxBorder", "blend", borderSection.blendModes[currentIndex])
                }
            }
        }

        Column {
            width: parent.width
            spacing: 4
            Text {
                text: qsTr("Join")
                color: Theme.c.textInspectorDecorations.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedComboBox {
                width: parent.width
                model: borderSection.joinLabels
                tooltip: qsTr("How the stroke turns a corner: sharp, rounded or cut off")
                currentIndex: Math.max(0, borderSection.joins.indexOf(borderSection.border.join || "round"))
                onActivated: inspector.setTextGroupKey("boxBorder", "join", borderSection.joins[currentIndex])
            }
        }

        Row {
            width: parent.width
            spacing: 8
            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text { text: qsTr("Dash"); color: Theme.c.textInspectorDecorations.foregroundMuted; font.pixelSize: Theme.fontSizeXs; font.family: Theme.fontFamily }
                ThemedComboBox {
                    width: parent.width
                    model: borderSection.dashLabels
                    currentIndex: Math.max(0, borderSection.dashes.indexOf(borderSection.border.dash || "solid"))
                    onActivated: inspector.setTextGroupKey("boxBorder", "dash", borderSection.dashes[currentIndex])
                }
            }
            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                visible: (borderSection.border.dash || "solid") !== "solid"
                Text { text: qsTr("Dash offset"); color: Theme.c.textInspectorDecorations.foregroundMuted; font.pixelSize: Theme.fontSizeXs; font.family: Theme.fontFamily }
                ThemedNumberField {
                    id: borderDashOffsetField
                    width: parent.width
                    from: -20; to: 20; decimals: 2; step: 0.25
                    Binding on value { when: !borderDashOffsetField.activeFocus; value: Number(borderSection.border.dashOffset) || 0 }
                    onEdited: v => inspector.setTextGroupKey("boxBorder", "dashOffset", v)
                }
            }
        }
    }

    CollapsibleSection {
        width: parent.width
        title: qsTr("Word highlight")
        tooltip: qsTr("Filled pill behind every word, sized to the word itself")
        collapsible: false
        showSeparator: false
        showSwitch: true
        switchChecked: inspector.textStyle.wordHighlight.enabled
        switchTooltip: qsTr("Filled pill behind every word, sized to the word itself")
        onSwitchToggled: on => inspector.setTextGroupKey("wordHighlight", "enabled", on)

        Row {
            width: parent.width
            spacing: 8

            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Thickness")
                    HoverHandler { id: tipHoverHlPad }
                    TapHandler {
                        id: tipTapHlPad
                        acceptedDevices: PointerDevice.TouchScreen
                        onLongPressed: tipHlPad.held = true
                        onPressedChanged: if (!pressed) tipHlPad.held = false
                    }
                    ThemedToolTip { id: tipHlPad; property bool held: false; text: qsTr("How far the pill extends past the word"); visible: tipHoverHlPad.hovered || held }
                    color: Theme.c.textInspectorDecorations.foregroundMuted
                    font.pixelSize: Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedNumberField {
                    id: wordHighlightPaddingField
                    to: 200
                    unit: "px"
                    width: parent.width
                    decimals: 1
                    step: 1
                    from: 0
                    onEdited: v => inspector.setTextGroupKey("wordHighlight", "padding", v)
                }
            }

            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Corner radius")
                    color: Theme.c.textInspectorDecorations.foregroundMuted
                    font.pixelSize: Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedNumberField {
                    id: wordHighlightRadiusField
                    to: 200
                    unit: "px"
                    width: parent.width
                    decimals: 1
                    step: 1
                    from: 0
                    onEdited: v => inspector.setTextGroupKey("wordHighlight", "radius", v)
                }
            }
        }

        Column {
            width: parent.width
            spacing: 4
            Text {
                text: qsTr("Highlight colour")
                color: Theme.c.textInspectorDecorations.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ColorSwatchField {
                hex: inspector.textStyle.wordHighlight.color
                tooltip: qsTr("Choose highlight colour")
                livePreview: true
                onPreviewed: value => inspector.previewTextGroupKey("wordHighlight", "color", value)
                onEdited: value => inspector.setTextGroupKey("wordHighlight", "color", value)
            }
        }
    }

    CollapsibleSection {
        width: parent.width
        title: qsTr("Underline")
        tooltip: qsTr("Draw a rule under each line of text")
        collapsible: false
        showSeparator: false
        showSwitch: true
        switchChecked: inspector.textStyle.underlineEnabled
        switchTooltip: qsTr("Draw a rule under each line of text")
        onSwitchToggled: on => inspector.setTextStyleKey("underlineEnabled", on)

        Row {
            width: parent.width
            spacing: 8

            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Thickness")
                    color: Theme.c.textInspectorDecorations.foregroundMuted
                    font.pixelSize: Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedNumberField {
                    id: underlineWidthField
                    to: 100
                    unit: "px"
                    width: parent.width
                    decimals: 1
                    step: 0.5
                    from: 0
                    onEdited: v => inspector.setTextStyleKey("underlineWidth", v)
                }
            }

            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Offset")
                    HoverHandler { id: tipHoverUnderlineOffset }
                    TapHandler {
                        id: tipTapUnderlineOffset
                        acceptedDevices: PointerDevice.TouchScreen
                        onLongPressed: tipUnderlineOffset.held = true
                        onPressedChanged: if (!pressed) tipUnderlineOffset.held = false
                    }
                    ThemedToolTip { id: tipUnderlineOffset; property bool held: false; text: qsTr("Gap between the baseline and the rule"); visible: tipHoverUnderlineOffset.hovered || held }
                    color: Theme.c.textInspectorDecorations.foregroundMuted
                    font.pixelSize: Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedNumberField {
                    id: underlineOffsetField
                    to: 200
                    unit: "px"
                    width: parent.width
                    decimals: 1
                    step: 1
                    from: -200
                    onEdited: v => inspector.setTextStyleKey("underlineOffset", v)
                }
            }
        }

        Column {
            width: parent.width
            spacing: 4
            Text {
                text: qsTr("Underline colour")
                color: Theme.c.textInspectorDecorations.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ColorSwatchField {
                hex: inspector.textStyle.underlineColor
                tooltip: qsTr("Choose underline colour")
                livePreview: true
                onPreviewed: value => inspector.previewTextStyleKey("underlineColor", value)
                onEdited: value => inspector.setTextStyleKey("underlineColor", value)
            }
        }
    }
}
