import QtQuick
import QtQuick.Controls.Basic
import Drift
Item {
    id: root

    property int clipDataRevision: 0
    readonly property clipView clipData: {
        Reactive.dependsOn(clipDataRevision)
        return EditorState.selectedClipData
    }
    readonly property bool hasSelection: clipData.id !== ""
    readonly property string clipKind: hasSelection ? clipData.kind : ""
    // Bumped when the renderer starts or stops drawing a clip's solid text flat.
    property int solidFallbackTick: 0
    readonly property string solid3dFallbackReason: {
        Reactive.dependsOn(solidFallbackTick)
        return hasTextStyle && textStyle.solid3d.enabled === true
                ? EditorState.solid3dFallbackReason(EditorState.selectedTrack, EditorState.selectedClip) : ""
    }
    readonly property bool hasTextStyle: hasSelection
                                         && (clipKind === "text" || clipKind === "subtitle" || clipKind === "generator")
    readonly property textStyleView textStyle: clipData.textStyle

    property int userStyleRevision: 0
    readonly property var presetStatus: {
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(userStyleRevision)
        return hasTextStyle ? EditorState.textPresetStatus(EditorState.selectedTrack, EditorState.selectedClip) : ({})
    }

    // The selected family's real weight ladder — never an invented one. Single-weight display faces
    // (Anton, Bebas Neue, Pacifico...) expose exactly one entry and no italic.
    readonly property var fontFamilyInfo: {
        Reactive.dependsOn(clipDataRevision)
        const catalog = EditorState.fontCatalog()
        for (let i = 0; i < catalog.length; ++i) {
            if (catalog[i].family === root.textStyle.fontFamily)
                return catalog[i]
        }
        return null
    }
    readonly property var availableWeights: fontFamilyInfo ? fontFamilyInfo.weights
                                                           : [100, 200, 300, 400, 500, 600, 700, 800, 900]
    // `variable` when the family has a wght axis; weight is then any integer in min..max.
    readonly property fontVariableWeight variableWeight: {
        Reactive.dependsOn(clipDataRevision)
        return fontFamilyInfo ? fontFamilyInfo.variableWeight
                              : EditorState.fontVariableWeight(root.textStyle.fontFamily)
    }
    readonly property bool familyHasItalic: fontFamilyInfo ? fontFamilyInfo.hasItalic : true

    readonly property var weightLabels: ({
                                             100: "Thin", 200: "ExtraLight", 300: "Light",
                                             400: "Regular", 500: "Medium", 600: "SemiBold",
                                             700: "Bold", 800: "ExtraBold", 900: "Black"
                                         })
    readonly property var caseOptions: ["none", "upper", "lower", "title", "sentence"]
    readonly property var caseLabels: [qsTr("As typed"), qsTr("UPPERCASE"), qsTr("lowercase"),
                                       qsTr("Title Case"), qsTr("Sentence case")]
    readonly property var accentRules:["none", "firstWord", "lastWord", "everyOther", "everyNth",
                                        "longestWord", "randomStable", "karaoke"]
    readonly property var accentRuleLabels: ["No accent", "First word", "Last word", "Every other word",
                                             "Every Nth word", "Longest word", "Random words",
                                             "Spoken word (karaoke)"]

    // ----- Layers / looks --------------------------------------------------
    readonly property list<shadingLayerView> layers: textStyle.layers
    // The fill the Type section's colour swatch edits: the front-most enabled fill, or the
    // front-most fill at all when every fill is hidden.
    readonly property var frontFill: {
        let fallback = null
        for (let i = root.layers.length - 1; i >= 0; --i) {
            const l = root.layers[i]
            if (l.kind !== "fill")
                continue
            if (l.enabled)
                return l
            if (!fallback)
                fallback = l
        }
        return fallback
    }
    readonly property string frontFillPaintKind: frontFill ? frontFill.paint.kind : "solid"
    readonly property string frontFillColor: {
        if (!root.frontFill)
            return "#ffffffff"
        const p = root.frontFill.paint
        if (root.frontFillPaintKind === "gradient") {
            const stops = p.gradient.stops
            return stops.length > 0 ? stops[0].color : "#ffffffff"
        }
        return p.color || "#ffffffff"
    }
    readonly property var looks: EditorState.textLooks()
    readonly property var selectedLook: {
        for (let i = 0; i < root.looks.length; ++i) {
            if (root.looks[i].id === root.textStyle.lookId)
                return root.looks[i]
        }
        return null
    }
    readonly property string lookSampleText: {
        const words = root.clipData.textContent.trim().split(/\s+/)
        const sample = words.length > 0 ? words[0] : ""
        return sample.length > 0 ? sample : qsTr("Aa")
    }
    property var expandedLayerIds: ({})

    // ----- Animation ---------------------------------------------------------
    property string animSlot: "in"
    property string animCategory: ""
    // Overrides the category while on: the Favorites chip shows starred presets from every category.
    property bool animFavoritesOnly: false
    property int favoritesTick: 0
    property int userAnimTick: 0
    readonly property list<textAnimationPresetView> animPresets: {
        Reactive.dependsOn(root.animSlot)
        Reactive.dependsOn(root.userAnimTick)
        return EditorState.textAnimationPresets(root.animSlot)
    }
    readonly property list<textAnimationCategoryView> animCategories: {
        Reactive.dependsOn(root.animSlot)
        Reactive.dependsOn(root.userAnimTick)
        return EditorState.textAnimationCategories(root.animSlot)
    }
    readonly property var animTileModel: {
        Reactive.dependsOn(root.favoritesTick)
        const filtered = root.animFavoritesOnly
                         ? root.animPresets.filter(p => EditorState.isAssetFavorite("textAnim", p.id))
                         : root.animCategory.length === 0
                           ? root.animPresets
                           : root.animPresets.filter(p => p.category === root.animCategory)
        const favs = filtered.filter(p => EditorState.isAssetFavorite("textAnim", p.id))
        const rest = filtered.filter(p => !EditorState.isAssetFavorite("textAnim", p.id))
        return [{ "id": "", "label": qsTr("None") }].concat(favs, rest)
    }
    readonly property textAnimationSetView animation: textStyle.animation
    readonly property textAnimationSlotView slotData: animSlot === "out" ? animation.out
                                                      : animSlot === "loop" ? animation.loop
                                                      : animation.in
    readonly property bool selectedPresetIsUser: slotHasPreset && slotData.preset.indexOf("user:") === 0
    readonly property bool slotHasPreset: slotData.preset.length > 0
    readonly property var selectedPreset: {
        for (let i = 0; i < root.animPresets.length; ++i) {
            if (root.animPresets[i].id === root.slotData.preset)
                return root.animPresets[i]
        }
        return null
    }
    readonly property bool presetDurationLocked: !!selectedPreset && selectedPreset.durationLocked
    readonly property bool presetUnitLocked: !!selectedPreset && selectedPreset.unitLocked
    readonly property bool presetOrderLocked: !!selectedPreset && selectedPreset.orderLocked
    readonly property bool presetEaseLocked: !!selectedPreset && selectedPreset.easeLocked
    readonly property bool presetStaggerLocked: !!selectedPreset && selectedPreset.staggerLocked
    readonly property var commonAnimParamIds: ["duration", "stagger", "unit", "order", "ease", "period"]
    readonly property var presetOwnParams: selectedPreset
                                           ? (selectedPreset.params || []).filter(p => root.commonAnimParamIds.indexOf(p.id) < 0)
                                           : []
    readonly property var animUnits: ["block", "character", "word", "line"]
    readonly property var animUnitLabels: [qsTr("Whole block"), qsTr("Character"), qsTr("Word"), qsTr("Line")]
    readonly property var animOrders: ["forward", "backward", "centerOut", "random"]
    readonly property var animOrderLabels: [qsTr("Forward"), qsTr("Backward"), qsTr("Center out"), qsTr("Random")]

    // Sub-page of the inspector: "text", "style" or "animate". Survives selection changes so a
    // pass over several clips stays on the page being worked in.
    property string textTab: "text"

    // "" shows the tabbed inspector. "font", "style", "effects", "animate" and "settings" show just
    // that slice with the tab bar hidden, for the phone's text page, which has its own tab strip.
    property string mode: ""
    readonly property bool showContent: mode === "" && textTab === "text"
    readonly property bool showFont: (mode === "" && textTab === "text") || mode === "font" || mode === "settings"
    readonly property bool showSpacing: (mode === "" && textTab === "text") || mode === "settings"
    readonly property bool showStyle: mode === "style" || mode === "effects" || (mode === "" && textTab === "style")
    readonly property bool showPreset: mode === "style" || (mode === "" && textTab === "style")
    readonly property bool showLook: mode === "effects" || (mode === "" && textTab === "style")
    readonly property bool showAnimate: mode === "animate" || (mode === "" && textTab === "animate")

    // The content field's user-dragged height and the id of the clip its text was loaded from,
    // so a commit can never land on a clip selected after the typing began.
    property real contentFieldHeight: 96
    property string contentClipId: ""
    readonly property bool contentDirty: root.clipKind === "text"
                                         && textPage.contentField.text !== root.clipData.textContent

    readonly property bool animPreviewRunning: previewStopTimer.running
    function stopAnimPreview() {
        previewStopTimer.stop()
        EditorState.playing = false
    }
    function openUpdateStyle() {
        const track = EditorState.selectedTrack
        const index = EditorState.selectedClip
        updateStyleDialog.targetTrack = track
        updateStyleDialog.targetIndex = index
        updateStyleDialog.targetId = root.clipData.id
        updateStyleDialog.presetId = root.presetStatus.id
        updateStyleDialog.openFor({ label: root.presetStatus.label })
    }

    function openResetStyle() {
        resetStyleDialog.targetTrack = EditorState.selectedTrack
        resetStyleDialog.targetIndex = EditorState.selectedClip
        resetStyleDialog.targetId = root.clipData.id
        resetStyleDialog.styleLabel = root.presetStatus.label
        resetStyleDialog.open()
    }

    function openSaveStyle() {
        saveStyleDialog.openWith(qsTr("Save text style"),
                                 qsTr("My style %1").arg(EditorState.userTextPresets().length + 1))
    }
    function importAnimationPreset() {
        const url = FileDialogs.openFile(qsTr("Import animation"),
                                         [qsTr("Animation presets (*.json *.lottie)")])
        if (!url || url.toString() === "")
            return
        const result = EditorState.importTextAnimationPreset(url, root.animSlot)
        if (!result.ok) {
            Toasts.error(result.error.length > 0 ? result.error : qsTr("Couldn’t import that animation."))
            return
        }
        root.animFavoritesOnly = false
        root.animCategory = "imported"
        if (result.unsupported.length > 0)
            Toasts.warning(qsTr("Imported, but some features aren’t supported: %1").arg(result.unsupported.join(", ")))
        else
            Toasts.info(qsTr("Animation imported."))
    }
    function exportAnimationPreset() {
        const url = FileDialogs.saveFile(qsTr("Export animation"), [qsTr("Animation preset (*.json)")],
                                         root.selectedPreset ? root.selectedPreset.label : "", "json")
        if (!url || url.toString() === "")
            return
        if (EditorState.exportUserTextAnimationPreset(root.slotData.preset, url))
            Toasts.info(qsTr("Animation exported."))
        else
            Toasts.error(qsTr("Couldn’t export the animation."))
    }
    function requestRenameAnimation() {
        renameAnimDialog.openWith(qsTr("Rename animation"), root.selectedPreset ? root.selectedPreset.label : "")
    }
    function requestDeleteAnimation() {
        deleteAnimDialog.open()
    }
    function openVoiceover() {
        voiceoverDialog.openFor(EditorState.selectedTrack, EditorState.selectedClip)
    }

    function applyText() {
        if (!root.hasSelection || root.clipKind !== "text" || root.clipData.id !== root.contentClipId)
            return
        EditorState.commitTextEdit(EditorState.selectedTrack, EditorState.selectedClip, textPage.contentField.text)
    }

    // Lands a freshly added text clip in its content field, where the inline editor used to open.
    function focusContent() {
        root.textTab = "text"
        textPage.contentField.forceActiveFocus()
        textPage.contentField.selectAll()
    }

    function sendTextStyle(style, preview) {
        if (preview)
            EditorState.previewSetTextStyle(EditorState.selectedTrack, EditorState.selectedClip, style)
        else
            EditorState.setTextStyle(EditorState.selectedTrack, EditorState.selectedClip, style)
    }
    function editableTextStyle() {
        // QML reads the bound style as a reference to a read-only property.
        // The controller's clip snapshot gives each edit its own writable value.
        return EditorState.clipAt(EditorState.selectedTrack, EditorState.selectedClip).textStyle
    }

    function setTextStyleKey(key, value) {
        let style = root.editableTextStyle()
        style[key] = value
        root.sendTextStyle(style, false)
    }
    // A colour picker's live value; no undo step until the picker commits through a setter.
    function previewTextStyleKey(key, value) {
        let style = root.editableTextStyle()
        style[key] = value
        root.sendTextStyle(style, true)
    }

    function setTextGroupKey(group, key, value) {
        let style = root.editableTextStyle()
        let inner = style[group]
        inner[key] = value
        style[group] = inner
        root.sendTextStyle(style, false)
    }
    function previewTextGroupKey(group, key, value) {
        let style = root.editableTextStyle()
        let inner = style[group]
        inner[key] = value
        style[group] = inner
        root.sendTextStyle(style, true)
    }

    function setTextAccentHighlightKey(key, value) {
        let style = root.editableTextStyle()
        let accent = style.accent
        let highlight = accent.highlight
        highlight[key] = value
        accent.highlight = highlight
        style.accent = accent
        root.sendTextStyle(style, false)
    }
    function previewTextAccentHighlightKey(key, value) {
        let style = root.editableTextStyle()
        let accent = style.accent
        let highlight = accent.highlight
        highlight[key] = value
        accent.highlight = highlight
        style.accent = accent
        root.sendTextStyle(style, true)
    }

    function setLayerExpanded(id, on) {
        const next = Object.assign({}, root.expandedLayerIds)
        if (on)
            next[id] = true
        else
            delete next[id]
        root.expandedLayerIds = next
    }

    function addLayer(kind) {
        const id = EditorState.addTextLayer(EditorState.selectedTrack, EditorState.selectedClip, kind)
        if (id && id.length > 0)
            root.setLayerExpanded(id, true)
    }

    function sendSlot(slot, preview) {
        if (preview)
            EditorState.previewSetTextAnimationSlot(EditorState.selectedTrack, EditorState.selectedClip, root.animSlot, slot)
        else
            EditorState.setTextAnimationSlot(EditorState.selectedTrack, EditorState.selectedClip, root.animSlot, slot)
    }
    function setSlotKey(key, value) {
        let slot = root.slotData
        slot[key] = value
        root.sendSlot(slot, false)
    }
    function previewSlotKey(key, value) {
        let slot = root.slotData
        slot[key] = value
        root.sendSlot(slot, true)
    }
    function setSlotParam(id, value, preview) {
        let slot = root.slotData
        const params = []
        let found = false
        for (let i = 0; i < slot.params.length; ++i) {
            const entry = slot.params[i]
            found = found || entry.key === id
            params.push({ "key": entry.key, "value": entry.key === id ? value : entry.value })
        }
        if (!found)
            params.push({ "key": id, "value": value })
        slot.params = params
        root.sendSlot(slot, preview)
    }
    function seekToSlotStart() {
        EditorState.playheadSeconds = EditorState.textAnimationSlotStartSeconds(
                    EditorState.selectedTrack, EditorState.selectedClip, root.animSlot)
    }
    function pickPreset(id) {
        if (id.length === 0) {
            EditorState.clearTextAnimationSlot(EditorState.selectedTrack, EditorState.selectedClip, root.animSlot)
            return
        }
        root.setSlotKey("preset", id)
        root.seekToSlotStart()
    }
    // Plays the slot from its start and stops once the last unit has finished.
    function previewAnimation() {
        root.seekToSlotStart()
        const s = root.slotData
        const length = root.animSlot === "loop" ? (Number(s.period) || 1) : (Number(s.duration) || 0.4)
        previewStopTimer.interval = Math.round((length + 4 * (Number(s.stagger) || 0) + 0.5) * 1000)
        EditorState.playing = true
        previewStopTimer.restart()
    }
    function revertCustomAnimation() {
        if (root.animation.in.custom)
            EditorState.clearTextAnimationSlot(EditorState.selectedTrack, EditorState.selectedClip, "in")
        if (root.animation.out.custom)
            EditorState.clearTextAnimationSlot(EditorState.selectedTrack, EditorState.selectedClip, "out")
        if (root.animation.loop.custom)
            EditorState.clearTextAnimationSlot(EditorState.selectedTrack, EditorState.selectedClip, "loop")
    }

    height: contentCol.height
    implicitHeight: contentCol.height

    // Keyframed style scalars ride the generic keyframe API as "text.<key>"; the key list comes
    // back inside textStyle.keyframes with times already on the timeline, like a mask's. `def`
    // tracks the static scalar so an unkeyed row shows the value the clip actually renders with.
    function textKeyframes(key) {
        const keys = root.textStyle.keyframes
        for (let i = 0; i < keys.length; ++i) {
            if (keys[i].prop === key)
                return keys[i].points
        }
        return []
    }
    function textProp(key, label, decimals) {
        const s = root.textStyle
        const def = key === "lineHeight" ? s.lineHeight
                  : key === "letterSpacing" ? s.letterSpacing
                  : key === "pathBend" ? s.pathBend
                  : s.pixelSize
        return { "key": "text." + key, "label": label, "def": def, "decimals": decimals }
    }

    function refreshFields() {
        if (root.hasSelection) {
            // A different clip replaces the field outright, unapplied typing included — the same
            // rule as the subtitle cue editor. The same clip's edits leave focused typing alone.
            const id = root.clipData.id
            if (id !== root.contentClipId) {
                root.contentClipId = id
                textPage.contentField.text = root.clipData.textContent
            } else if (!textPage.contentField.activeFocus) {
                textPage.contentField.text = root.clipData.textContent
            }
        }
        if (!root.hasTextStyle)
            return
        const s = root.textStyle
        if (stylePage.boxRadiusField && !stylePage.boxRadiusField.activeFocus)
            stylePage.boxRadiusField.value = s.boxRadius
        if (stylePage.wordHighlightPaddingField && !stylePage.wordHighlightPaddingField.activeFocus)
            stylePage.wordHighlightPaddingField.value = s.wordHighlight.padding
        if (stylePage.wordHighlightRadiusField && !stylePage.wordHighlightRadiusField.activeFocus)
            stylePage.wordHighlightRadiusField.value = s.wordHighlight.radius
        if (stylePage.underlineWidthField && !stylePage.underlineWidthField.activeFocus)
            stylePage.underlineWidthField.value = s.underlineWidth
        if (stylePage.underlineOffsetField && !stylePage.underlineOffsetField.activeFocus)
            stylePage.underlineOffsetField.value = s.underlineOffset
        if (stylePage.accentEveryNField && !stylePage.accentEveryNField.activeFocus)
            stylePage.accentEveryNField.value = s.accent.n
        if (stylePage.accentSizeScaleField && !stylePage.accentSizeScaleField.activeFocus)
            stylePage.accentSizeScaleField.value = s.accent.sizeScale
        if (stylePage.accentOutlineWidthField && !stylePage.accentOutlineWidthField.activeFocus)
            stylePage.accentOutlineWidthField.value = s.accent.outlineWidth
        if (stylePage.accentPillGlideField && !stylePage.accentPillGlideField.activeFocus)
            stylePage.accentPillGlideField.value = s.accent.highlight.tweenMs
    }

    Connections {
        target: EditorState
        function onSelectionChanged() { root.clipDataRevision++; root.refreshFields() }
        function onSelectedClipDataChanged() { root.clipDataRevision++; root.refreshFields() }
        function onTracksChanged() { root.clipDataRevision++; root.refreshFields() }
        function onAssetFavoritesChanged() { root.favoritesTick++ }
        function onSolid3dFallbackChanged() { root.solidFallbackTick++ }
    }

    Component.onCompleted: refreshFields()
    // The Properties panel unloads this tab when another is picked; land typed text first.
    Component.onDestruction: {
        if (contentDirty)
            applyText()
    }

    Timer {
        id: previewStopTimer
        repeat: false
        onTriggered: EditorState.playing = false
    }

    Column {
        id: contentCol
        width: root.width
        spacing: Theme.spacingMd

        TextInspectorTabBar {
            width: parent.width
            visible: root.mode === ""
            textTab: root.textTab
            onTabSelected: function(tabId) { root.textTab = tabId }
        }

        TextInspectorTextPage {
            id: textPage
            width: parent.width
            inspector: root
        }

        TextInspectorStylePage {
            id: stylePage
            width: parent.width
            inspector: root
        }

        TextInspectorAnimatePage {
            id: animatePage
            width: parent.width
            inspector: root
        }
    }

    NameDialog {
        id: saveStyleDialog
        onSubmitted: name => EditorState.saveTextStyleAsPreset(EditorState.selectedTrack,
                                                               EditorState.selectedClip, name)
    }

    Connections {
        target: EditorState
        function onUserTextAnimationPresetsChanged() { root.userAnimTick++ }
        function onUserTextPresetsChanged() { root.userStyleRevision++ }
    }

    SavedTextStyleDialog {
        id: updateStyleDialog
        saving: true
        property int targetTrack: -1
        property int targetIndex: -1
        property string targetId: ""
        property string presetId: ""
        property bool offerApply: false

        onConfirmed: {
            if (EditorState.clipAt(targetTrack, targetIndex).id !== targetId
                || EditorState.textPresetStatus(targetTrack, targetIndex).id !== presetId)
                return
            offerApply = EditorState.updateTextStylePreset(targetTrack, targetIndex, "preset").ok
        }

        onClosed: {
            if (!offerApply)
                return
            offerApply = false
            applyUpdatedStyleDialog.presetId = presetId
            applyUpdatedStyleDialog.openFor(EditorState.textPresetTargets(presetId, -1, -1))
        }
    }

    SavedTextStyleDialog {
        id: applyUpdatedStyleDialog
        afterUpdate: true
        property string presetId: ""
        onConfirmed: skipLocalChanges => EditorState.applySavedTextPreset(presetId, skipLocalChanges)
    }

    ThemedDialog {
        id: resetStyleDialog
        title: qsTr("Reset to saved style?")
        acceptText: qsTr("Reset style")
        rejectText: qsTr("Cancel")
        property int targetTrack: -1
        property int targetIndex: -1
        property string targetId: ""
        property string styleLabel: ""
        contentItem: Text {
            text: qsTr("Discard this text element’s local style changes and use the latest saved version of “%1”.")
                .arg(resetStyleDialog.styleLabel)
            wrapMode: Text.WordWrap
            color: Theme.c.textInspectorPresetSection.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSm
        }
        onAccepted: {
            if (EditorState.clipAt(targetTrack, targetIndex).id === targetId)
                EditorState.refreshTextStyle(targetTrack, targetIndex, true)
        }
    }

    NameDialog {
        id: renameAnimDialog
        acceptText: qsTr("Rename")
        onSubmitted: name => EditorState.renameUserTextAnimationPreset(root.slotData.preset, name)
    }

    ThemedDialog {
        id: deleteAnimDialog
        title: qsTr("Delete animation")
        acceptText: qsTr("Delete")
        acceptVariant: "destructive"
        preferredWidth: Theme.dialogWidthSm
        acceptOnReturn: false
        onAccepted: {
            const id = root.slotData.preset
            root.pickPreset("")
            EditorState.deleteUserTextAnimationPreset(id)
        }

        contentItem: ThemedLabel {
            width: parent ? parent.width : 320
            wrapMode: Text.WordWrap
            text: qsTr("Remove “%1” from your imported animations? It is also cleared from the selected clip.")
                      .arg(root.selectedPreset ? root.selectedPreset.label : "")
        }
    }

    VoiceoverDialog {
        id: voiceoverDialog
    }
}
