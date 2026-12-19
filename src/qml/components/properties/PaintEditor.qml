import QtQuick
import Drift
// Paint editor for a fill or stroke layer of a text or shape clip: solid colour, gradient, image
// texture or a shader effect. Every write sends the whole layer with the edited paint through setStyleLayer.
Column {
    id: root

    property string layerId: ""
    property shadingLayerView shadingLayer
    property var styleData: ({})
    property string keyPrefix: "text"

    readonly property textPaintView paint: shadingLayer.paint
    readonly property string kind: paint.kind || "solid"
    readonly property var effects: EditorState.textPaintEffects()
    readonly property textShaderEffectView effect: paint.effect
    readonly property textTextureView texture: paint.texture
    readonly property bool videoSource: root.texture.source === "video"
    readonly property string textureAsset: root.texture.asset || ""
    readonly property string textureName: {
        if (root.textureAsset !== "") {
            Reactive.dependsOn(AssetLibrary.badgeRevision)
            const index = AssetLibrary.indexOfId(root.textureAsset)
            return index >= 0 ? AssetLibrary.assetAt(index).name : qsTr("Missing media")
        }
        return root.texture.path ? String(root.texture.path).split("/").pop() : ""
    }
    readonly property bool hasTexture: root.textureAsset !== "" || !!root.texture.path
    readonly property var effectSpec: {
        for (let i = 0; i < root.effects.length; ++i) {
            if (root.effects[i].id === root.effect.id)
                return root.effects[i]
        }
        return root.effects.length > 0 ? root.effects[0] : null
    }
    // The stored effect params are typed ({id: {type, value}}); the slot editor takes plain values.
    readonly property var effectValues: {
        const out = {}
        const params = root.effect.params
        for (let i = 0; i < params.length; ++i)
            out[params[i].key] = params[i].value
        return out
    }

    spacing: Theme.spacingMd

    function sendPaint(paint, preview) {
        let layer = root.shadingLayer
        layer.paint = paint
        if (preview)
            EditorState.previewSetStyleLayer(EditorState.selectedTrack, EditorState.selectedClip, root.layerId, layer)
        else
            EditorState.setStyleLayer(EditorState.selectedTrack, EditorState.selectedClip, root.layerId, layer)
    }
    function setPaintKey(key, value) {
        let paint = root.paint
        paint[key] = value
        root.sendPaint(paint, false)
    }
    function previewPaintKey(key, value) {
        let paint = root.paint
        paint[key] = value
        root.sendPaint(paint, true)
    }
    // `values` is a set of texture fields written together, such as a source with its path and asset.
    function setTextureKeys(values) {
        let paint = root.paint
        let texture = paint.texture
        for (const key in values)
            texture[key] = values[key]
        paint.texture = texture
        root.sendPaint(paint, false)
    }
    function setEffectId(id) {
        let paint = root.paint
        let effect = paint.effect
        effect.id = id
        effect.params = []
        paint.effect = effect
        root.sendPaint(paint, false)
    }
    function setEffectParam(id, value, preview) {
        let type = "scalar"
        const specs = root.effectSpec ? root.effectSpec.params : []
        for (let i = 0; i < specs.length; ++i) {
            if (specs[i].id === id)
                type = specs[i].type
        }
        let paint = root.paint
        let effect = paint.effect
        if (root.effectSpec)
            effect.id = root.effectSpec.id
        const params = []
        let found = false
        for (let i = 0; i < effect.params.length; ++i) {
            const entry = effect.params[i]
            found = found || entry.key === id
            params.push({ "key": entry.key, "type": entry.key === id ? type : entry.type,
                          "value": entry.key === id ? value : entry.value })
        }
        if (!found)
            params.push({ "key": id, "type": type, "value": value })
        effect.params = params
        paint.effect = effect
        root.sendPaint(paint, preview)
    }
    function chooseTexture() {
        const url = FileDialogs.openFile(qsTr("Texture Image"),
                                         [FileDialogs.extensionFilter(qsTr("Images (%1)"), ["png", "jpg", "jpeg", "webp"])])
        if (url != "")
            root.setTextureKeys({ "path": url.toString().replace(/^file:\/\//, "") })
    }

    BinAssetPicker {
        id: binPicker
        currentAssetId: root.textureAsset
        importTitle: qsTr("Texture Video")
        onPicked: assetId => root.setTextureKeys({ "asset": assetId, "path": "" })
    }

    Row {
        width: parent.width
        spacing: 8

        Column {
            width: (parent.width - parent.spacing) / 2
            spacing: 4
            Text {
                text: qsTr("Paint")
                color: Theme.c.paintEditor.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedComboBox {
                width: parent.width
                readonly property var kinds: ["solid", "gradient", "texture", "effect"]
                model: [qsTr("Solid"), qsTr("Gradient"), qsTr("Texture"), qsTr("Effect")]
                currentIndex: Math.max(0, kinds.indexOf(root.kind))
                onActivated: root.setPaintKey("kind", kinds[currentIndex])
            }
        }

        Column {
            width: (parent.width - parent.spacing) / 2
            spacing: 4
            visible: root.kind === "solid"
            Text {
                text: qsTr("Colour")
                color: Theme.c.paintEditor.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ColorSwatchField {
                hex: root.paint.color || "#ffffffff"
                tooltip: qsTr("Choose the paint colour")
                livePreview: true
                onPreviewed: value => root.previewPaintKey("color", value)
                onEdited: value => root.setPaintKey("color", value)
            }
        }
    }

    GradientStopEditor {
        width: parent.width
        visible: root.kind === "gradient"
        layerId: root.layerId
        shadingLayer: root.shadingLayer
        styleData: root.styleData
        keyPrefix: root.keyPrefix
    }

    Column {
        width: parent.width
        spacing: Theme.spacingMd
        visible: root.kind === "texture"

        Row {
            spacing: Theme.spacingSm
            ThemedToggleButton {
                text: qsTr("Image")
                checked: !root.videoSource
                tooltip: qsTr("Fill from a still image")
                onClicked: root.setTextureKeys({ "source": "image", "path": "", "asset": "" })
            }
            ThemedToggleButton {
                text: qsTr("Video")
                checked: root.videoSource
                tooltip: qsTr("Show a playing video through the text")
                onClicked: root.setTextureKeys({ "source": "video", "path": "", "asset": "" })
            }
        }

        Row {
            width: parent.width
            spacing: 8
            ThemedButton {
                glyph: Theme.icons.image
                text: root.videoSource ? (root.hasTexture ? qsTr("Change video…") : qsTr("Choose video…"))
                                       : (root.hasTexture ? qsTr("Change image…") : qsTr("Choose image…"))
                onClicked: root.videoSource ? binPicker.open() : root.chooseTexture()
            }
            Text {
                width: parent.width - parent.spacing - 130
                anchors.verticalCenter: parent.verticalCenter
                text: root.hasTexture ? root.textureName
                                      : (root.videoSource ? qsTr("No video") : qsTr("No image"))
                elide: Text.ElideMiddle
                color: Theme.c.paintEditor.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
        }

        Row {
            width: parent.width
            spacing: 8

            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Fit")
                    color: Theme.c.paintEditor.foregroundMuted
                    font.pixelSize: Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                Row {
                    spacing: Theme.spacingSm
                    ThemedToggleButton {
                        text: qsTr("Tile")
                        checked: root.texture.tile === true
                        tooltip: qsTr("Repeat the image across the layer")
                        onClicked: root.setTextureKeys({ "tile": true })
                    }
                    ThemedToggleButton {
                        text: qsTr("Cover")
                        checked: root.texture.tile !== true
                        tooltip: qsTr("Stretch one copy of the image, or fit the video, over the layer")
                        onClicked: root.setTextureKeys({ "tile": false })
                    }
                }
            }

            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Scale")
                    color: Theme.c.paintEditor.foregroundMuted
                    font.pixelSize: Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedNumberField {
                    id: textureScaleField
                    width: parent.width
                    decimals: 2
                    step: 0.1
                    from: 0.01
                    to: 100
                    unit: "x"
                    Binding on value {
                        when: !textureScaleField.activeFocus
                        value: root.texture.scale !== undefined ? Number(root.texture.scale) : 1
                    }
                    onEdited: v => root.setTextureKeys({ "scale": v })
                }
            }
        }

        Column {
            width: (parent.width - 8) / 2
            spacing: 4
            Text {
                text: qsTr("Angle")
                color: Theme.c.paintEditor.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedNumberField {
                id: textureAngleField
                width: parent.width
                decimals: 0
                step: 5
                from: -360
                to: 360
                unit: "°"
                Binding on value {
                    when: !textureAngleField.activeFocus
                    value: Number(root.texture.angle) || 0
                }
                onEdited: v => root.setTextureKeys({ "angle": v })
            }
        }

        Row {
            width: parent.width
            spacing: 8
            visible: root.videoSource

            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Start at")
                    color: Theme.c.paintEditor.foregroundMuted
                    font.pixelSize: Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedNumberField {
                    id: videoOffsetField
                    width: parent.width
                    decimals: 2
                    step: 0.1
                    from: 0
                    to: 36000
                    unit: "s"
                    Binding on value {
                        when: !videoOffsetField.activeFocus
                        value: Number(root.texture.videoOffset) || 0
                    }
                    onEdited: v => root.setTextureKeys({ "videoOffset": v })
                }
            }

            Column {
                width: (parent.width - parent.spacing) / 2
                spacing: 4
                Text {
                    text: qsTr("Speed")
                    color: Theme.c.paintEditor.foregroundMuted
                    font.pixelSize: Theme.fontSizeXs
                    font.family: Theme.fontFamily
                }
                ThemedNumberField {
                    id: videoSpeedField
                    width: parent.width
                    decimals: 2
                    step: 0.1
                    from: 0.01
                    to: 100
                    unit: "x"
                    Binding on value {
                        when: !videoSpeedField.activeFocus
                        value: root.texture.videoSpeed !== undefined ? Number(root.texture.videoSpeed) : 1
                    }
                    onEdited: v => root.setTextureKeys({ "videoSpeed": v })
                }
            }
        }

        ThemedToggleButton {
            visible: root.videoSource
            text: qsTr("Loop")
            checked: root.texture.videoLoop !== false
            tooltip: qsTr("Restart the video when it ends, otherwise hold its last frame")
            onClicked: root.setTextureKeys({ "videoLoop": root.texture.videoLoop === false })
        }
    }

    Column {
        width: parent.width
        spacing: Theme.spacingMd
        visible: root.kind === "effect"

        Column {
            width: parent.width
            spacing: 4
            Text {
                text: qsTr("Effect")
                color: Theme.c.paintEditor.foregroundMuted
                font.pixelSize: Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedComboBox {
                width: parent.width
                model: root.effects.map(e => e.label)
                currentIndex: {
                    for (let i = 0; i < root.effects.length; ++i) {
                        if (root.effects[i].id === root.effect.id)
                            return i
                    }
                    return 0
                }
                onActivated: root.setEffectId(root.effects[currentIndex].id)
            }
        }

        TextParamSlots {
            width: parent.width
            specs: root.effectSpec ? root.effectSpec.params : []
            values: root.effectValues
            onChanged: (id, value) => root.setEffectParam(id, value, false)
            onPreviewChanged: (id, value) => root.setEffectParam(id, value, true)
            onDragStarted: EditorState.beginPreviewDrag(qsTr("Adjust paint effect"))
            onDragEnded: EditorState.commitPreviewDrag()
        }
    }
}
