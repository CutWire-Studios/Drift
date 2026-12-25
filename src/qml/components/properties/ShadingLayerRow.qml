import QtQuick
import Drift
// One row of a text or shape clip's shading stack. The list is shown front-most first, so
// `position` counts from the front while the stored order (what moveStyleLayer takes) counts
// from the back.
Column {
    id: row

    property shadingLayerView layerData
    // The style map the layer belongs to; its `keyframes` feed the diamonds.
    property var styleData: ({})
    // "text" or "shape": the keyframe prop prefix the clip's style answers to.
    property string keyPrefix: "text"
    property int position: 0
    property int count: 0
    // Owned by the inspector, keyed by layer id, so it survives reorders and delegate rebuilds.
    property bool expanded: false

    signal toggleRequested()

    readonly property string layerId: (layerData && layerData.id) || ""
    readonly property int storedIndex: count - 1 - position
    readonly property string kind: (layerData && layerData.kind) || "fill"
    readonly property var paint: (layerData && layerData.paint) || ({})
    readonly property string paintKind: paint.kind || "solid"
    readonly property bool layerEnabled: !!layerData && layerData.enabled !== false
    readonly property var kindLabels: ({ "fill": qsTr("Fill"), "stroke": qsTr("Stroke"), "shadow": qsTr("Shadow"),
                                         "glow": qsTr("Glow"), "extrude": qsTr("Extrude") })
    readonly property var paintLabels: ({ "solid": qsTr("Solid"), "gradient": qsTr("Gradient"),
                                          "texture": qsTr("Texture"), "effect": qsTr("Effect") })
    readonly property var kindGlyphs: ({ "fill": Theme.icons.type, "stroke": Theme.icons.shapes,
                                         "shadow": Theme.icons.moon, "glow": Theme.icons.sun,
                                         "extrude": Theme.icons.layers })
    readonly property var blendModes: BlendModes.ids
    readonly property var blendLabels: BlendModes.labels
    readonly property var blendSections: BlendModes.sections
    readonly property bool longShadow: kind === "extrude" && layerData.extrudeMode === "long"
    readonly property var strokeAligns: ["center", "outside", "inside"]
    readonly property var strokeAlignLabels: [qsTr("Centre"), qsTr("Outside"), qsTr("Inside")]
    readonly property var dashes: ["solid", "dash", "dot", "dashdot"]
    readonly property var dashLabels: [qsTr("Solid"), qsTr("Dashed"), qsTr("Dotted"), qsTr("Dash-dot")]
    readonly property var joins: ["miter", "round", "bevel"]
    readonly property var joinLabels: [qsTr("Miter"), qsTr("Round"), qsTr("Bevel")]
    readonly property var caps: ["butt", "round", "square"]
    readonly property var capLabels: [qsTr("Butt"), qsTr("Round"), qsTr("Square")]
    readonly property bool sketchy: Number(row.layerData.sketchLength) > 0 || Number(row.layerData.sketchDeviation) > 0
    property bool sketchExpanded: false

    width: parent ? parent.width : 200
    spacing: 6

    function setLayer(key, value) {
        let layer = row.layerData
        layer[key] = value
        EditorState.setStyleLayer(EditorState.selectedTrack, EditorState.selectedClip, row.layerId, layer)
    }
    function previewLayer(key, value) {
        let layer = row.layerData
        layer[key] = value
        EditorState.previewSetStyleLayer(EditorState.selectedTrack, EditorState.selectedClip, row.layerId, layer)
    }
    function setLayerColor(value) {
        let layer = row.layerData
        let paint = layer.paint
        paint.color = value
        layer.paint = paint
        EditorState.setStyleLayer(EditorState.selectedTrack, EditorState.selectedClip, row.layerId, layer)
    }
    function previewLayerColor(value) {
        let layer = row.layerData
        let paint = layer.paint
        paint.color = value
        layer.paint = paint
        EditorState.previewSetStyleLayer(EditorState.selectedTrack, EditorState.selectedClip, row.layerId, layer)
    }
    function keyframes(field) {
        const name = "layer." + row.layerId + "." + field
        const entry = (row.styleData.keyframes || []).find(e => e.prop === name)
        return entry ? entry.points : []
    }
    function prop(field, label, decimals) {
        return { "key": row.keyPrefix + ".layer." + row.layerId + "." + field, "label": label,
                 "def": Number(row.layerData[field]) || 0, "decimals": decimals }
    }

    ShadingLayerHeader { shading: row }

    Column {
        width: parent.width
        spacing: Theme.spacingMd
        visible: row.expanded
        opacity: row.layerEnabled ? 1 : 0.45
        leftPadding: Theme.spacingSm
        rightPadding: Theme.spacingSm

        Grid {
            width: parent.width - parent.leftPadding - parent.rightPadding
            columns: Theme.touchInput && Theme.compact ? 1 : 2
            spacing: 8

            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: row.prop("opacity", qsTr("Opacity"), 2)
                keyframeList: row.keyframes("opacity")
                useSlider: true
                sliderFrom: 0
                sliderTo: 1
            }

            Column {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Blend")
                    color: Theme.c.shadingLayerRow.foregroundMuted
                    font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedComboBox {
                    width: parent.width
                    model: row.blendLabels
                    sections: row.blendSections
                    currentIndex: Math.max(0, row.blendModes.indexOf(row.layerData.blend || "normal"))
                    onActivated: row.setLayer("blend", row.blendModes[currentIndex])
                }
            }
        }

        ThemedToggleButton {
            visible: row.kind === "fill"
            text: qsTr("Knockout")
            checked: row.layerData.knockout === true
            tooltip: qsTr("Cut the text out of everything beneath it, such as a background box, instead of painting it")
            onClicked: row.setLayer("knockout", row.layerData.knockout !== true)
        }

        // Fill and stroke carry a full paint; the back layers are colour only.
        PaintEditor {
            width: parent.width - parent.leftPadding - parent.rightPadding
            visible: row.kind === "fill" || row.kind === "stroke"
            layerId: row.layerId
            shadingLayer: row.layerData
            styleData: row.styleData
            keyPrefix: row.keyPrefix
        }

        Grid {
            width: parent.width - parent.leftPadding - parent.rightPadding
            columns: Theme.touchInput && Theme.compact ? 1 : 2
            spacing: 8
            visible: row.kind === "stroke"

            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: row.prop("width", qsTr("Width"), 1)
                keyframeList: row.keyframes("width")
                useSlider: true
                sliderFrom: 0
                sliderTo: 100
                unit: "px"
            }

            Column {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Placement")
                    color: Theme.c.shadingLayerRow.foregroundMuted
                    font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedComboBox {
                    width: parent.width
                    model: row.strokeAlignLabels
                    tooltip: qsTr("Centre the stroke on the outline, grow it outward, or keep it inside")
                    currentIndex: Math.max(0, row.strokeAligns.indexOf(row.layerData.strokeAlign || "outside"))
                    onActivated: row.setLayer("strokeAlign", row.strokeAligns[currentIndex])
                }
            }
        }

        Grid {
            width: parent.width - parent.leftPadding - parent.rightPadding
            columns: Theme.touchInput && Theme.compact ? 1 : 2
            spacing: 8
            visible: row.kind === "stroke"

            Column {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Dash")
                    color: Theme.c.shadingLayerRow.foregroundMuted
                    font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedComboBox {
                    width: parent.width
                    model: row.dashLabels
                    currentIndex: Math.max(0, row.dashes.indexOf(row.layerData.dash || "solid"))
                    onActivated: row.setLayer("dash", row.dashes[currentIndex])
                }
            }

            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                visible: (row.layerData.dash || "solid") !== "solid"
                propDef: row.prop("dashOffset", qsTr("Dash offset"), 2)
                keyframeList: row.keyframes("dashOffset")
                useSlider: true
                sliderFrom: -20
                sliderTo: 20
            }
        }

        Grid {
            width: parent.width - parent.leftPadding - parent.rightPadding
            columns: Theme.touchInput && Theme.compact ? 1 : 2
            spacing: 8
            visible: row.kind === "stroke"

            Column {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Join")
                    color: Theme.c.shadingLayerRow.foregroundMuted
                    font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedComboBox {
                    width: parent.width
                    model: row.joinLabels
                    tooltip: qsTr("How the stroke turns a corner: sharp, rounded or cut off")
                    currentIndex: Math.max(0, row.joins.indexOf(row.layerData.join || "round"))
                    onActivated: row.setLayer("join", row.joins[currentIndex])
                }
            }

            Column {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Cap")
                    color: Theme.c.shadingLayerRow.foregroundMuted
                    font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedComboBox {
                    width: parent.width
                    model: row.capLabels
                    tooltip: qsTr("How the stroke ends on open paths and dashes: flat, rounded or squared off")
                    currentIndex: Math.max(0, row.caps.indexOf(row.layerData.cap || "round"))
                    onActivated: row.setLayer("cap", row.caps[currentIndex])
                }
            }
        }

        Column {
            width: (parent.width - parent.leftPadding - parent.rightPadding - 8) / 2
            spacing: 4
            visible: row.kind === "stroke" && (row.layerData.join || "round") === "miter"
            Text {
                text: qsTr("Miter limit")
                color: Theme.c.shadingLayerRow.foregroundMuted
                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedNumberField {
                id: miterLimitField
                width: parent.width
                decimals: 1
                step: 0.5
                from: 1
                to: 100
                Binding on value {
                    when: !miterLimitField.activeFocus
                    value: row.layerData.miterLimit === undefined ? 4 : Number(row.layerData.miterLimit)
                }
                onEdited: v => row.setLayer("miterLimit", Math.max(1, Math.min(100, v)))
            }
        }

        Grid {
            width: parent.width - parent.leftPadding - parent.rightPadding
            columns: Theme.touchInput && Theme.compact ? 1 : 2
            spacing: 8
            visible: row.kind === "stroke"

            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: row.prop("trimStart", qsTr("Trim start"), 2)
                keyframeList: row.keyframes("trimStart")
                useSlider: true
                sliderFrom: 0
                sliderTo: 1
                percent: true
            }
            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: { "key": row.keyPrefix + ".layer." + row.layerId + ".trimEnd", "label": qsTr("Trim end"),
                           "def": row.layerData.trimEnd !== undefined ? Number(row.layerData.trimEnd) : 1, "decimals": 2 }
                keyframeList: row.keyframes("trimEnd")
                useSlider: true
                sliderFrom: 0
                sliderTo: 1
                percent: true
            }
        }

        // Hand-drawn jitter on the outline, for fills and strokes.
        Column {
            width: parent.width - parent.leftPadding - parent.rightPadding
            spacing: Theme.spacingSm
            visible: row.kind === "stroke" || row.kind === "fill"

            Row {
                spacing: 4
                IconButton {
                    glyph: row.sketchExpanded || row.sketchy ? Theme.icons.chevronDown : Theme.icons.chevronRight
                    variant: "ghost"
                    buttonSize: 20
                    iconSize: 11
                    anchors.verticalCenter: parent.verticalCenter
                    onClicked: row.sketchExpanded = !row.sketchExpanded
                }
                Text {
                    text: qsTr("Sketchy")
                    anchors.verticalCenter: parent.verticalCenter
                    color: row.sketchy ? Theme.c.shadingLayerRow.foreground : Theme.c.shadingLayerRow.foregroundMuted
                    font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                    font.family: Theme.fontFamily
                    MouseArea {
                        anchors.fill: parent
                        onClicked: row.sketchExpanded = !row.sketchExpanded
                    }
                }
            }

            Column {
                width: parent.width
                spacing: Theme.spacingMd
                visible: row.sketchExpanded || row.sketchy

                Grid {
                    width: parent.width
                    columns: Theme.touchInput && Theme.compact ? 1 : 2
                    spacing: 8
                    PropertyKeyframeRow {
                        width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                        propDef: row.prop("sketchLength", qsTr("Segment"), 1)
                        keyframeList: row.keyframes("sketchLength")
                        useSlider: true
                        sliderFrom: 0
                        sliderTo: 60
                        unit: "px"
                    }
                    PropertyKeyframeRow {
                        width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                        propDef: row.prop("sketchDeviation", qsTr("Wobble"), 1)
                        keyframeList: row.keyframes("sketchDeviation")
                        useSlider: true
                        sliderFrom: 0
                        sliderTo: 30
                        unit: "px"
                    }
                    PropertyKeyframeRow {
                        width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                        propDef: row.prop("sketchSeed", qsTr("Seed"), 0)
                        keyframeList: row.keyframes("sketchSeed")
                    }
                }

                Row {
                    spacing: 8
                    readonly property int boilFrames: Number(row.layerData.sketchBoilFrames) || 0
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Boil")
                        color: Theme.c.shadingLayerRow.foregroundMuted
                        font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                        font.family: Theme.fontFamily
                    }
                    ThemedSwitch {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: parent.boilFrames > 0
                        onToggled: row.setLayer("sketchBoilFrames", checked ? 2 : 0)
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: parent.boilFrames > 0
                        text: qsTr("every")
                        color: Theme.c.shadingLayerRow.foregroundMuted
                        font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                        font.family: Theme.fontFamily
                    }
                    ThemedNumberField {
                        id: boilFramesField
                        anchors.verticalCenter: parent.verticalCenter
                        visible: parent.boilFrames > 0
                        width: 72
                        decimals: 0
                        step: 1
                        from: 1
                        to: 24
                        Binding on value {
                            when: !boilFramesField.activeFocus
                            value: parent.boilFrames || 2
                        }
                        onEdited: v => row.setLayer("sketchBoilFrames", Math.max(1, Math.min(24, Math.round(v))))
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: parent.boilFrames > 0
                        text: qsTr("frames")
                        color: Theme.c.shadingLayerRow.foregroundMuted
                        font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                        font.family: Theme.fontFamily
                    }
                }
            }
        }

        Column {
            width: parent.width - parent.leftPadding - parent.rightPadding
            spacing: 4
            visible: row.kind === "shadow" || row.kind === "glow" || row.kind === "extrude"
            Text {
                text: qsTr("Colour")
                color: Theme.c.shadingLayerRow.foregroundMuted
                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ColorSwatchField {
                hex: row.paint.color || "#ff000000"
                tooltip: qsTr("Choose the layer colour")
                livePreview: true
                onPreviewed: value => row.previewLayerColor(value)
                onEdited: value => row.setLayerColor(value)
            }
        }

        Grid {
            width: parent.width - parent.leftPadding - parent.rightPadding
            columns: Theme.touchInput && Theme.compact ? 1 : 2
            spacing: 8
            visible: row.kind === "shadow"

            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: row.prop("offsetX", qsTr("Offset X"), 1)
                keyframeList: row.keyframes("offsetX")
                useSlider: true
                sliderFrom: -500
                sliderTo: 500
                unit: "px"
            }
            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: row.prop("offsetY", qsTr("Offset Y"), 1)
                keyframeList: row.keyframes("offsetY")
                useSlider: true
                sliderFrom: -500
                sliderTo: 500
                unit: "px"
            }
        }

        Grid {
            width: parent.width - parent.leftPadding - parent.rightPadding
            columns: Theme.touchInput && Theme.compact ? 1 : 2
            spacing: 8
            visible: row.kind === "shadow" || row.kind === "glow"

            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: row.prop("blur", row.kind === "glow" ? qsTr("Radius") : qsTr("Blur"), 1)
                keyframeList: row.keyframes("blur")
                useSlider: true
                sliderFrom: 0
                sliderTo: 200
                unit: "px"
            }
            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: row.prop("spread", qsTr("Spread"), 1)
                keyframeList: row.keyframes("spread")
                useSlider: true
                sliderFrom: -50
                sliderTo: 100
                unit: "px"
            }
        }

        Column {
            width: parent.width - parent.leftPadding - parent.rightPadding
            spacing: 4
            visible: row.kind === "extrude" && row.keyPrefix === "text"
            Text {
                text: qsTr("Mode")
                color: Theme.c.shadingLayerRow.foregroundMuted
                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedComboBox {
                width: parent.width
                model: [qsTr("Stacked"), qsTr("Long shadow")]
                tooltip: qsTr("Stack darkening copies, or sweep one long shadow that can fade out")
                currentIndex: row.longShadow ? 1 : 0
                onActivated: row.setLayer("extrudeMode", currentIndex === 1 ? "long" : "extrude")
            }
        }

        Grid {
            width: parent.width - parent.leftPadding - parent.rightPadding
            columns: Theme.touchInput && Theme.compact ? 1 : 2
            spacing: 8
            visible: row.kind === "extrude"

            PropertyKeyframeRow {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                propDef: row.prop("width", row.longShadow ? qsTr("Length") : qsTr("Depth"), 1)
                keyframeList: row.keyframes("width")
                useSlider: true
                sliderFrom: 0
                sliderTo: row.longShadow ? 400 : 100
                unit: "px"
            }

            Column {
                width: Theme.touchInput && Theme.compact ? parent.width : (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Angle")
                    color: Theme.c.shadingLayerRow.foregroundMuted
                    font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedNumberField {
                    id: extrudeAngleField
                    width: parent.width
                    decimals: 0
                    step: 5
                    from: -360
                    to: 360
                    unit: "°"
                    Binding on value {
                        when: !extrudeAngleField.activeFocus
                        value: Number(row.layerData.extrudeAngle) || 0
                    }
                    onEdited: v => row.setLayer("extrudeAngle", v)
                }
            }
        }

        Column {
            width: parent.width - parent.leftPadding - parent.rightPadding
            spacing: 4
            visible: row.kind === "extrude" && !row.longShadow
            Text {
                text: qsTr("Darken")
                HoverHandler { id: darkenHover }
                ThemedToolTip {
                    text: qsTr("How much the extruded side fades toward black")
                    visible: darkenHover.hovered
                }
                color: Theme.c.shadingLayerRow.foregroundMuted
                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedSlider {
                id: darkenSlider
                lockWhilePlaying: true
                width: parent.width
                label: qsTr("Darken")
                from: 0
                to: 1
                stepSize: 0.01
                Binding on value {
                    when: !darkenSlider.pressed
                    value: Number(row.layerData.extrudeDarken) || 0
                }
                onMoved: {
                    if (pressed)
                        row.previewLayer("extrudeDarken", value)
                    else
                        row.setLayer("extrudeDarken", value)
                }
                onPressedChanged: {
                    if (pressed)
                        EditorState.beginPreviewDrag(qsTr("Adjust extrude"))
                    else
                        EditorState.commitPreviewDrag()
                }
            }
        }

        Column {
            width: parent.width - parent.leftPadding - parent.rightPadding
            spacing: 4
            visible: row.longShadow
            Text {
                text: qsTr("Tail colour")
                color: Theme.c.shadingLayerRow.foregroundMuted
                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ColorSwatchField {
                hex: row.layerData.extrudeColorEnd || row.paint.color || "#ff000000"
                tooltip: qsTr("The colour the shadow ramps to at its tail; lower its alpha to fade out")
                livePreview: true
                onPreviewed: value => row.previewLayer("extrudeColorEnd", value)
                onEdited: value => row.setLayer("extrudeColorEnd", value)
            }
        }

        Column {
            width: parent.width - parent.leftPadding - parent.rightPadding
            spacing: 4
            visible: row.longShadow
            Text {
                text: qsTr("Fade")
                color: Theme.c.shadingLayerRow.foregroundMuted
                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedSlider {
                id: fadeSlider
                lockWhilePlaying: true
                width: parent.width
                label: qsTr("Fade")
                from: 0
                to: 1
                stepSize: 0.01
                Binding on value {
                    when: !fadeSlider.pressed
                    value: Number(row.layerData.extrudeFade) || 0
                }
                onMoved: {
                    if (pressed)
                        row.previewLayer("extrudeFade", value)
                    else
                        row.setLayer("extrudeFade", value)
                }
                onPressedChanged: {
                    if (pressed)
                        EditorState.beginPreviewDrag(qsTr("Adjust long shadow"))
                    else
                        EditorState.commitPreviewDrag()
                }
            }
        }
    }
}
