pragma Singleton
import QtQuick
import Drift

// Design tokens for the app shell and panel surfaces, plus shared layout,
// typography and iconography constants. Color, metric, type and motion values
// are loaded from JSON by ThemeManager; the property names below are the ones
// the rest of the app already binds to.
//
// Control chrome (buttons, inputs, chips, dialogs) lives in
// src/qml/components/Themed*.qml — use those; do not re-skin Qt controls inline.
QtObject {
    id: theme

    // --- Platform keyboard shortcuts -----------------------------------------
    // Shortcut strings stored by EditorState use a portable/canonical notation:
    //
    //   Ctrl  = primary application accelerator
    //           Command on macOS, Control on Windows/Linux
    //
    // This keeps project/settings data portable while the UI and actual Shortcut
    // objects follow the conventions of the operating system.
    readonly property bool isMacOS: Qt.platform.os === "osx"
    readonly property bool isWindows: Qt.platform.os === "windows"
    readonly property bool isLinux: Qt.platform.os === "linux"

    function nativeShortcutSequence(sequence) {
        // Qt already performs the native Apple modifier mapping:
        //
        //   Ctrl -> Command (⌘)
        //   Meta -> physical Control (⌃)
        //   Alt  -> Option (⌥)
        //
        // Therefore the canonical shortcut string must be passed through
        // unchanged. Converting Ctrl to Meta here would incorrectly turn
        // Command shortcuts into physical Control shortcuts on macOS.
        return sequence
    }

    // Arrow chords are dispatched from the editor FocusScope after the focused
    // item, not as ApplicationShortcut — that matcher misses Left/Right on some
    // Wayland compositors, and would steal the keys from text fields if it did fire.
    function shortcutSequenceUsesArrowKey(sequence) {
        if (!sequence || sequence.length === 0)
            return false
        const parts = sequence.split("+")
        const key = parts[parts.length - 1]
        return key === "Left" || key === "Right" || key === "Up" || key === "Down"
    }

    function isArrowKey(key) {
        return key === Qt.Key_Left || key === Qt.Key_Right || key === Qt.Key_Up || key === Qt.Key_Down
    }

    // The Shortcut sequences for a window-local action, following the keymap as it changes.
    function shortcutSequences(actionId) {
        void EditorState.keymap.chords
        return EditorState.keymap.bindings(actionId).map(nativeShortcutSequence)
    }

    function shortcutDisplay(sequence) {
        if (!sequence || sequence.length === 0)
            return ""
        return EditorState.keymap.displayText(sequence)
    }

    function platformShortcutText(text) {
        if (!text || !isMacOS)
            return text

        // Used for prose/tooltips such as "Ctrl+scroll" and
        // "Shift for 5s", preserving the translated sentence itself.
        return text
            .replace(/Ctrl/g, "⌘")
            .replace(/Alt/g, "⌥")
            .replace(/Shift/g, "⇧")
            .replace(/Meta/g, "⌘")
    }

    function primaryModifierPressed(modifiers) {
        // On macOS Qt maps Command to ControlModifier by default.
        // On Windows/Linux this is the physical Control key.
        return (modifiers & Qt.ControlModifier) !== 0
    }


    // One loader per file: the UI ships static Inter instances under the family "Inter UI",
    // so the Essential Fonts addon's "Inter" cannot shadow them whichever registers last.
    property FontLoader _interRegular: FontLoader { source: "qrc:/qt/qml/Drift/resources/fonts/InterUI-Regular.ttf" }
    property FontLoader _interMedium: FontLoader { source: "qrc:/qt/qml/Drift/resources/fonts/InterUI-Medium.ttf" }
    property FontLoader _interSemiBold: FontLoader { source: "qrc:/qt/qml/Drift/resources/fonts/InterUI-SemiBold.ttf" }
    property FontLoader _interBold: FontLoader { source: "qrc:/qt/qml/Drift/resources/fonts/InterUI-Bold.ttf" }
    property FontLoader _interItalic: FontLoader { source: "qrc:/qt/qml/Drift/resources/fonts/InterUI-Italic.ttf" }

    readonly property string fontFamily: ThemeManager.fontFamily || _interRegular.name || "sans-serif"
    readonly property string monoFontFamily: ThemeManager.monoFontFamily

    // --- Light/dark mode: follows the OS until the user picks a side -----------
    // Qt.styleHints.colorScheme is live-updated by the platform theme (Qt 6.5+).
    // Once toggled, the choice lives in QSettings via EditorState.preferences and survives
    // restarts; it is app-wide, not stored per project.
    //
    // A single-variant user theme reports its own variant here. That binding reads
    // ThemeManager.effectiveVariant and must not be written back by setVariant, or the
    // two sides chase each other. The toggle records the requested side and selects
    // the system theme, which is what actually loads a built-in.
    readonly property bool systemPrefersDark: Qt.styleHints.colorScheme !== Qt.Light
    // Single-variant user themes report their own side. A pinned built-in does
    // too: setVariant will not unpin it, and the header checkmarks read darkMode.
    // Selection "system" follows the appearance preference, otherwise the OS.
    // setVariant at startup must not be what loads a built-in over DRIFT_THEME;
    // ThemeManager keeps that override until select().
    readonly property bool darkMode: {
        if (ThemeManager.appearanceFollowsTheme)
            return ThemeManager.effectiveVariant === "dark"
        if (ThemeManager.selection === "dark" || ThemeManager.selection === "light")
            return ThemeManager.selection === "dark"
        return EditorState.preferences.darkModeOverridden
               ? EditorState.preferences.darkModePreferred
               : systemPrefersDark
    }

    function toggleDarkMode() {
        setDarkMode(!darkMode)
    }

    function setDarkMode(enabled) {
        const side = enabled ? "dark" : "light"
        EditorState.preferences.setDarkModePreference(enabled)
        if (ThemeManager.appearanceFollowsTheme) {
            // setVariant only stores the side while a single-variant theme is up.
            ThemeManager.setVariant(side)
            ThemeManager.select("system")
            return
        }
        if (ThemeManager.selection === "dark" || ThemeManager.selection === "light")
            ThemeManager.select(side)
    }

    function syncVariant() {
        ThemeManager.setVariant(darkMode ? "dark" : "light")
    }

    // Startup stays synchronous so the matching built-in is on screen before the
    // first frame. A deferred swap would paint the constructor's dark theme and
    // flash light sessions. Later changes wait until darkMode has finished
    // evaluating: setVariant loads a theme, and doing that mid-evaluation is a
    // binding loop.
    Component.onCompleted: syncVariant()
    onDarkModeChanged: Qt.callLater(syncVariant)

    // Per-component tokens. Each group is lowerCamel of the QML type name.
    readonly property ThemeComponents c: ThemeManager.tokens.components

    // Shell palettes for both variants, not just the one currently applied.
    readonly property var _dark: ({
        appBackground: ThemeManager.builtinToken("dark", "semantic.surface.app"),
        foreground: ThemeManager.builtinToken("dark", "semantic.foreground"),
        border: ThemeManager.builtinToken("dark", "semantic.border"),
        accent: ThemeManager.builtinToken("dark", "semantic.accent"),
        accentForeground: ThemeManager.builtinToken("dark", "semantic.accentForeground"),
        mutedForeground: ThemeManager.builtinToken("dark", "semantic.mutedForeground"),
        popoverHover: ThemeManager.builtinToken("dark", "semantic.popoverHover"),
        panelBackground: ThemeManager.builtinToken("dark", "semantic.surface.panel"),
        panelForeground: ThemeManager.builtinToken("dark", "semantic.panel.foreground"),
        panelBorder: ThemeManager.builtinToken("dark", "semantic.panel.border"),
        panelAccent: ThemeManager.builtinToken("dark", "semantic.panel.accent"),
        panelAccentForeground: ThemeManager.builtinToken("dark", "semantic.panel.accentForeground"),
        panelMuted: ThemeManager.builtinToken("dark", "semantic.panel.muted"),
        panelSecondaryBg: ThemeManager.builtinToken("dark", "semantic.panel.secondary.background"),
        panelSecondaryBorder: ThemeManager.builtinToken("dark", "semantic.panel.secondary.border"),
        panelSecondaryForeground: ThemeManager.builtinToken("dark", "semantic.panel.secondary.foreground")
    })
    readonly property var _light: ({
        appBackground: ThemeManager.builtinToken("light", "semantic.surface.app"),
        foreground: ThemeManager.builtinToken("light", "semantic.foreground"),
        border: ThemeManager.builtinToken("light", "semantic.border"),
        accent: ThemeManager.builtinToken("light", "semantic.accent"),
        accentForeground: ThemeManager.builtinToken("light", "semantic.accentForeground"),
        mutedForeground: ThemeManager.builtinToken("light", "semantic.mutedForeground"),
        popoverHover: ThemeManager.builtinToken("light", "semantic.popoverHover"),
        panelBackground: ThemeManager.builtinToken("light", "semantic.surface.panel"),
        panelForeground: ThemeManager.builtinToken("light", "semantic.panel.foreground"),
        panelBorder: ThemeManager.builtinToken("light", "semantic.panel.border"),
        panelAccent: ThemeManager.builtinToken("light", "semantic.panel.accent"),
        panelAccentForeground: ThemeManager.builtinToken("light", "semantic.panel.accentForeground"),
        panelMuted: ThemeManager.builtinToken("light", "semantic.panel.muted"),
        panelSecondaryBg: ThemeManager.builtinToken("light", "semantic.panel.secondary.background"),
        panelSecondaryBorder: ThemeManager.builtinToken("light", "semantic.panel.secondary.border"),
        panelSecondaryForeground: ThemeManager.builtinToken("light", "semantic.panel.secondary.foreground")
    })
    readonly property var _palette: darkMode ? _dark : _light

    // --- Colors: app shell ---------------------------------------------------
    readonly property color appBackground: ThemeManager.tokens.semantic.surface.app
    readonly property color foreground: ThemeManager.tokens.semantic.foreground
    readonly property color border: ThemeManager.tokens.semantic.border
    readonly property color accent: ThemeManager.tokens.semantic.accent
    readonly property color accentForeground: ThemeManager.tokens.semantic.accentForeground
    readonly property color mutedForeground: ThemeManager.tokens.semantic.mutedForeground
    readonly property color popoverHover: ThemeManager.tokens.semantic.popoverHover

    // --- Colors: panel surfaces ------------------------------------------------
    readonly property color panelBackground: ThemeManager.tokens.semantic.surface.panel
    readonly property color panelForeground: ThemeManager.tokens.semantic.panel.foreground
    readonly property color panelBorder: ThemeManager.tokens.semantic.panel.border
    readonly property color panelAccent: ThemeManager.tokens.semantic.panel.accent
    readonly property color panelAccentForeground: ThemeManager.tokens.semantic.panel.accentForeground
    readonly property color panelMuted: ThemeManager.tokens.semantic.panel.muted
    // Slider groove — lighter than panelMuted in dark mode so the track reads at rest.
    readonly property color sliderTrack: ThemeManager.tokens.semantic.panel.sliderTrack
    // Scrollbar track + handle (timeline horizontal bar, panel flickables).
    readonly property color scrollbarTrack: ThemeManager.tokens.semantic.panel.scrollbar.track
    readonly property color scrollbarHandle: ThemeManager.tokens.semantic.panel.scrollbar.handle
    readonly property color scrollbarHandleHover: ThemeManager.tokens.semantic.panel.scrollbar.handleHover
    readonly property color scrollbarHandlePressed: ThemeManager.tokens.semantic.panel.scrollbar.handlePressed
    // Bottom-sheet drag pill. panelBorder sat under the 3:1 non-text floor in both themes.
    readonly property color sheetHandle: ThemeManager.tokens.semantic.panel.sheetHandle
    readonly property color panelSecondaryBg: ThemeManager.tokens.semantic.panel.secondary.background
    readonly property color panelSecondaryBorder: ThemeManager.tokens.semantic.panel.secondary.border
    readonly property color panelSecondaryForeground: ThemeManager.tokens.semantic.panel.secondary.foreground

    // --- Colors: shared semantic ------------------------------------------------
    readonly property color primary: ThemeManager.tokens.semantic.primary
    readonly property color primaryForeground: ThemeManager.tokens.semantic.primaryForeground
    // `primary` as a foreground on a panel. The brand amber fails contrast on the
    // light panel; dark mode keeps the amber. Fills still use `primary`.
    readonly property color accentOnPanel: ThemeManager.tokens.semantic.accentOnPanel
    readonly property color destructive: ThemeManager.tokens.semantic.destructive
    readonly property color constructive: ThemeManager.tokens.semantic.constructive
    readonly property color warning: ThemeManager.tokens.semantic.warning
    readonly property color focusRing: ThemeManager.tokens.semantic.focusRing

    readonly property color exportGradientTop: ThemeManager.semantic.export.gradientTop
    readonly property color exportGradientBottom: ThemeManager.semantic.export.gradientBottom
    readonly property color exportGlow: ThemeManager.semantic.export.glow

    // Scrims sit on photographic content, so they do not follow the app theme.
    readonly property color scrimColor: ThemeManager.tokens.semantic.scrim
    readonly property color scrimStrong: ThemeManager.tokens.semantic.scrimStrong
    readonly property color overlayColor: ThemeManager.tokens.semantic.overlay
    readonly property color guideStrong: ThemeManager.tokens.semantic.guide.strong
    readonly property color guideMedium: ThemeManager.tokens.semantic.guide.medium
    readonly property color guideWeak: ThemeManager.tokens.semantic.guide.weak
    readonly property color onMedia: ThemeManager.tokens.semantic.onMedia
    readonly property color snapGuide: ThemeManager.tokens.semantic.timeline.snapGuide
    readonly property color skeletonColor: ThemeManager.tokens.semantic.skeleton
    readonly property color skeletonHighlight: ThemeManager.tokens.semantic.skeletonHighlight

    // --- Colors: timeline clip types -------------------------------------------
    readonly property color clipText: ThemeManager.tokens.semantic.clip.text
    readonly property color clipSubtitle: ThemeManager.tokens.semantic.clip.subtitle
    readonly property color clipAudio: ThemeManager.tokens.semantic.clip.audio
    readonly property color clipGraphic: ThemeManager.tokens.semantic.clip.graphic
    readonly property color clipEffect: ThemeManager.tokens.semantic.clip.effect
    readonly property color clipComposite: ThemeManager.tokens.semantic.clip.composite
    readonly property color clipProxy: ThemeManager.tokens.semantic.clip.proxy
    readonly property color clipProxyForeground: ThemeManager.tokens.semantic.clip.proxyForeground
    readonly property color clipProxyBand: ThemeManager.tokens.semantic.clip.proxyBand
    readonly property color clipEditFriendly: ThemeManager.tokens.semantic.clip.editFriendly
    readonly property color clipEditFriendlyForeground: ThemeManager.tokens.semantic.clip.editFriendlyForeground
    readonly property color clipAdjustmentVideo: ThemeManager.tokens.semantic.clip.adjustment.video
    readonly property color clipAdjustmentAudio: ThemeManager.tokens.semantic.clip.adjustment.audio
    readonly property color clipAdjustmentMask: ThemeManager.tokens.semantic.clip.adjustment.mask
    readonly property color clipTransform: ThemeManager.tokens.semantic.clip.transform
    readonly property color clipVideoOverview: ThemeManager.tokens.semantic.clip.videoOverview
    readonly property color transitionOverlap: ThemeManager.tokens.semantic.clip.transitionOverlap
    readonly property color waveformColor: ThemeManager.tokens.semantic.clip.waveform
    readonly property color panelWaveformColor: ThemeManager.tokens.semantic.clip.panelWaveform
    readonly property color beatBarColor: ThemeManager.tokens.semantic.clip.beat.bar
    readonly property color beatGridColor: ThemeManager.tokens.semantic.clip.beat.grid
    readonly property color beatOnsetColor: ThemeManager.tokens.semantic.clip.beat.onset
    readonly property color clipVideoPlaceholder: ThemeManager.tokens.semantic.clip.videoPlaceholder
    // Fixed dark in both themes: a white surround in light mode left the video floating.
    readonly property color previewLetterbox: ThemeManager.tokens.semantic.preview.letterbox
    readonly property color textStylePreviewBg: ThemeManager.tokens.semantic.preview.textStyleBackground
    readonly property color textStylePreviewBorder: ThemeManager.tokens.semantic.preview.textStyleBorder

    // --- Colors: 3D transform gizmo --------------------------------------------
    readonly property color gizmoX: ThemeManager.tokens.semantic.gizmo.x
    readonly property color gizmoY: ThemeManager.tokens.semantic.gizmo.y
    readonly property color gizmoZ: ThemeManager.tokens.semantic.gizmo.z
    readonly property color gizmoUniform: ThemeManager.tokens.semantic.gizmo.uniform
    readonly property color gizmoHot: ThemeManager.tokens.semantic.gizmo.hot

    // A token group as a plain object, for C++ items whose style property is a QVariantMap.
    function plainMap(group) {
        const out = {}
        for (const key of group.keys())
            out[key] = group[key]
        return out
    }

    // --- Colors: keyframe curves ------------------------------------------------
    readonly property var keyframeCurveColors: ThemeManager.tokens.semantic.keyframe.curves
    readonly property var keyframeCurveRamp: ThemeManager.tokens.semantic.keyframe.ramp
    // The curve colours as KeyframeRowsModel takes them, one entry per property that has its own.
    readonly property list<keyframeLaneColor> keyframeLaneColors: keyframeCurveColors.keys().map(
        k => ({ "prop": k, "color": keyframeCurveColors[k] }))
    function keyframeCurveColor(prop) {
        if (!prop)
            return keyframeCurveRamp[0]
        if (keyframeCurveColors[prop])
            return keyframeCurveColors[prop]
        let hash = 0
        for (let i = 0; i < prop.length; ++i)
            hash = (hash * 31 + prop.charCodeAt(i)) & 0x7fffffff
        return keyframeCurveRamp[hash % keyframeCurveRamp.length]
    }

    // --- Radius --------------------------------------------------------------
    readonly property real radiusSm: ThemeManager.tokens.metrics.radius.sm
    readonly property real radiusMd: ThemeManager.tokens.metrics.radius.md
    readonly property real radiusLg: ThemeManager.tokens.metrics.radius.lg
    readonly property real radiusXs: ThemeManager.tokens.metrics.radius.xs
    readonly property real radiusPill: ThemeManager.tokens.metrics.radius.pill

    // --- Spacing scale ---------------------------------------------------------
    readonly property real spacingXs: ThemeManager.tokens.metrics.spacing.xs
    readonly property real spacingSm: ThemeManager.tokens.metrics.spacing.sm
    readonly property real spacingMd: ThemeManager.tokens.metrics.spacing.md
    readonly property real spacingLg: ThemeManager.tokens.metrics.spacing.lg
    readonly property real spacingXl: ThemeManager.tokens.metrics.spacing.xl
    readonly property real spacing2xl: ThemeManager.tokens.metrics.spacing.xxl
    readonly property real spacing3xl: ThemeManager.tokens.metrics.spacing.xxxl

    // --- Control metrics -------------------------------------------------------
    // controlHeight is the alignment baseline: text fields, combo boxes and text
    // buttons all share it so adjacent controls in a Row line up.
    //
    // Two independent axes, deliberately not one boolean.
    //
    //   sizeClass  — how much room there is. Drives which shell runs and whether a layout
    //                collapses to a single pane. A narrow window on a desktop is "compact".
    //   touchInput — what is pointing at it. Drives hit-target growth. A touchscreen laptop
    //                at 1400dp is touch but not compact; a 500dp mouse-driven window is the
    //                reverse.
    //
    // liftDragRequired is derived rather than a third axis: a platform DragHandler cannot
    // leave a bottom sheet, and the sheet is a consequence of being compact, not of being
    // touched — so a mouse user in the compact shell needs the lift gesture too.
    property real windowWidth: 0                        // pushed by the root window
    property real keyboardInset: 0                      // soft-keyboard overlap with the window bottom, pushed by the root window
    property string sizeClassOverride: ""               // "compact" | "medium" | "expanded"
    property string inputModeOverride: ""               // "touch" | "pointer"

    readonly property string sizeClass: sizeClassOverride.length > 0 ? sizeClassOverride
                                      : windowWidth <= 0 ? (Qt.platform.os === "android" ? "compact" : "expanded")
                                      : windowWidth < 600 ? "compact"
                                      : windowWidth < 840 ? "medium"
                                      : "expanded"
    readonly property bool compact: sizeClass === "compact"

    readonly property bool pointerPrimary: inputModeOverride.length > 0
                                         ? inputModeOverride === "pointer"
                                         : !(Qt.platform.os === "android" || Qt.platform.os === "ios")
    readonly property bool touchInput: !pointerPrimary
    readonly property bool liftDragRequired: touchInput || compact

    // Retained as an alias so existing call sites keep compiling.
    readonly property bool touchUi: touchInput

    // Reads touchUi, so the binding follows both the theme document and the input mode.
    function inputMetric(metric) {
        return touchUi ? metric.touch : metric.pointer
    }

    // The phone layout draws controls small and keeps the finger area at androidMinTouchTarget
    // through an invisible hit region in each control, never by inflating the layout.
    readonly property bool phone: touchInput && compact
    readonly property real controlHeight: phone ? androidControlHeight : inputMetric(ThemeManager.tokens.metrics.controlHeight)
    readonly property real controlHeightSm: phone ? androidChipHeight : inputMetric(ThemeManager.tokens.metrics.controlHeightSm)
    readonly property real iconButtonSize: phone ? androidIconButtonVisual : inputMetric(ThemeManager.tokens.metrics.iconButtonSize)
    readonly property real borderWidth: ThemeManager.tokens.metrics.borderWidth
    readonly property real borderWidthFocus: ThemeManager.tokens.metrics.borderWidthFocus

    // --- Icon sizes ------------------------------------------------------------
    readonly property real iconSizeSm: ThemeManager.tokens.metrics.iconSize.sm
    readonly property real iconSizeMd: ThemeManager.tokens.metrics.iconSize.md
    readonly property real iconSizeBase: ThemeManager.tokens.metrics.iconSize.base
    readonly property real iconSizeLg: ThemeManager.tokens.metrics.iconSize.lg
    readonly property real iconSizeXl: ThemeManager.tokens.metrics.iconSize.xl

    // --- Motion ----------------------------------------------------------------
    function easingNamed(name) {
        switch (name) {
        case "Linear": return Easing.Linear
        case "InQuad": return Easing.InQuad
        case "OutQuad": return Easing.OutQuad
        case "InOutQuad": return Easing.InOutQuad
        case "InCubic": return Easing.InCubic
        case "OutCubic": return Easing.OutCubic
        case "InOutCubic": return Easing.InOutCubic
        case "InQuart": return Easing.InQuart
        case "OutQuart": return Easing.OutQuart
        case "InOutQuart": return Easing.InOutQuart
        case "InQuint": return Easing.InQuint
        case "OutQuint": return Easing.OutQuint
        case "InOutQuint": return Easing.InOutQuint
        case "OutExpo": return Easing.OutExpo
        case "InOutExpo": return Easing.InOutExpo
        default: return Easing.OutQuint
        }
    }

    readonly property int durationFast: ThemeManager.tokens.motion.durationFast
    readonly property int durationBase: ThemeManager.tokens.motion.durationBase
    readonly property int durationSlow: ThemeManager.tokens.motion.durationSlow
    readonly property int durationPress: ThemeManager.tokens.motion.durationPress
    readonly property int easing: easingNamed(ThemeManager.tokens.motion.easing)
    readonly property int easingInOut: easingNamed(ThemeManager.tokens.motion.easingInOut)
    readonly property real pressScale: ThemeManager.tokens.motion.pressScale
    readonly property int tooltipDelay: ThemeManager.tokens.motion.tooltipDelay

    // --- Dialog widths ---------------------------------------------------------
    readonly property real dialogWidthSm: ThemeManager.tokens.metrics.dialog.widthSm
    readonly property real dialogWidthMd: ThemeManager.tokens.metrics.dialog.widthMd
    readonly property real dialogWidthLg: ThemeManager.tokens.metrics.dialog.widthLg
    readonly property real dialogMargin: ThemeManager.tokens.metrics.dialog.margin

    // --- Typography ------------------------------------------------------------
    readonly property real fontSizeXs: ThemeManager.tokens.typography.fontSize.xs
    readonly property real fontSizeSm: ThemeManager.tokens.typography.fontSize.sm
    readonly property real fontSizeBase: ThemeManager.tokens.typography.fontSize.base
    readonly property real fontSizeTiny: ThemeManager.tokens.typography.fontSize.tiny
    readonly property real fontSizeTick: ThemeManager.tokens.typography.fontSize.tick
    readonly property real fontSizeCard: ThemeManager.tokens.typography.fontSize.card

    // --- Layout: chrome ------------------------------------------------------
    readonly property real headerHeight: ThemeManager.tokens.metrics.headerHeight
    readonly property real panelGap: ThemeManager.tokens.metrics.panelGap
    readonly property real pagePadding: ThemeManager.tokens.metrics.pagePadding

    // --- Layout: assets panel -----------------------------------------------
    readonly property real panelHeaderHeight: inputMetric(ThemeManager.tokens.metrics.panelHeaderHeight)
    readonly property real tabRailWidth: inputMetric(ThemeManager.tokens.metrics.tabRailWidth)
    readonly property real tabRailLabelWidth: Math.round(tabRailWidth * 1.75)
    readonly property real assetCardWidth: ThemeManager.tokens.metrics.assetCardWidth
    readonly property real assetCardGap: ThemeManager.tokens.metrics.assetCardGap

    readonly property var categoryColors: ThemeManager.tokens.semantic.category
    function categoryColor(index) {
        const colors = categoryColors
        if (!colors || colors.length === 0)
            return primary
        return colors[Math.abs(index) % colors.length]
    }

    // --- Layout: preview panel -----------------------------------------------
    readonly property real previewTransportPadding: ThemeManager.tokens.metrics.previewTransportPadding

    // --- Layout: timeline ------------------------------------------------------
    readonly property real timelineToolbarHeight: ThemeManager.tokens.metrics.timeline.toolbarHeight
    readonly property real timelineOverviewHeight: ThemeManager.tokens.metrics.timeline.overviewHeight
    readonly property real timelineRulerHeight: phone ? ThemeManager.tokens.metrics.android.rulerHeight : ThemeManager.tokens.metrics.timeline.rulerHeight
    readonly property real timelineBookmarkRowHeight: ThemeManager.tokens.metrics.timeline.bookmarkRowHeight
    readonly property real trackHeightVideo: phone ? ThemeManager.tokens.metrics.android.trackHeightVideo : ThemeManager.tokens.metrics.timeline.trackHeightVideo
    readonly property real trackHeightAudio: phone ? ThemeManager.tokens.metrics.android.trackHeightAudio : ThemeManager.tokens.metrics.timeline.trackHeightAudio
    readonly property real trackHeightText: inputMetric(ThemeManager.tokens.metrics.timeline.trackHeightText)
    readonly property real trackHeightSubtitle: inputMetric(ThemeManager.tokens.metrics.timeline.trackHeightSubtitle)
    readonly property real trackHeightShape: ThemeManager.tokens.metrics.timeline.trackHeightShape
    readonly property real trackHeightAdjustment: inputMetric(ThemeManager.tokens.metrics.timeline.trackHeightAdjustment)
    readonly property real adjustmentLaneHeight: inputMetric(ThemeManager.tokens.metrics.timeline.adjustmentLaneHeight)
    readonly property real adjustmentRibbonHeight: ThemeManager.tokens.metrics.timeline.adjustmentRibbonHeight
    readonly property real trackGap: ThemeManager.tokens.metrics.timeline.trackGap
    readonly property real newTrackHitSlop: ThemeManager.tokens.metrics.timeline.newTrackHitSlop
    readonly property real trackLabelsWidth: ThemeManager.tokens.metrics.timeline.trackLabelsWidth
    readonly property real pixelsPerSecondBase: ThemeManager.tokens.metrics.timeline.pixelsPerSecondBase
    readonly property real timelineEndPadFraction: ThemeManager.tokens.metrics.timeline.endPadFraction
    readonly property real timelineEndPadMinPx: ThemeManager.tokens.metrics.timeline.endPadMinPx
    readonly property real playheadLineWidth: ThemeManager.tokens.metrics.timeline.playheadLineWidth
    readonly property real playheadHandleSize: ThemeManager.tokens.metrics.timeline.playheadHandleSize
    readonly property real playheadSeekGrabWidth: ThemeManager.tokens.metrics.timeline.playheadSeekGrabWidth
    readonly property real clipSelectionRingWidth: ThemeManager.tokens.metrics.timeline.clipSelectionRingWidth
    readonly property real clipHeaderBandHeight: ThemeManager.tokens.metrics.timeline.clipHeaderBandHeight
    readonly property real clipTrimHandleWidth: ThemeManager.tokens.metrics.timeline.clipTrimHandleWidth
    readonly property real clipMinInteractiveWidth: ThemeManager.tokens.metrics.timeline.clipMinInteractiveWidth
    readonly property real clipControlsMinWidth: clipMinInteractiveWidth
    readonly property real clipMinWidth: 2
    readonly property real timelineBakeStripHeight: 4

    // --- Layout: Android / touch -----------------------------------------------
    readonly property real androidIconButtonSize: ThemeManager.tokens.metrics.android.iconButtonSize
    readonly property real androidTimelineToolbarHeight: ThemeManager.tokens.metrics.android.timelineToolbarHeight
    readonly property real androidPreviewTransportHeight: ThemeManager.tokens.metrics.android.previewTransportHeight
    readonly property real androidTopBarHeight: ThemeManager.tokens.metrics.android.topBarHeight
    readonly property real androidBottomRailHeight: ThemeManager.tokens.metrics.android.bottomRailHeight
    readonly property real androidClipToolbarHeight: ThemeManager.tokens.metrics.android.clipToolbarHeight
    readonly property real androidSplitterHeight: ThemeManager.tokens.metrics.android.splitterHeight
    readonly property real androidSheetHeightFraction: ThemeManager.tokens.metrics.android.sheetHeightFraction
    readonly property real androidSheetExpandedFraction: ThemeManager.tokens.metrics.android.sheetExpandedFraction
    readonly property real androidSheetHeaderHeight: ThemeManager.tokens.metrics.android.sheetHeaderHeight
    readonly property real androidSheetDismissFraction: ThemeManager.tokens.metrics.android.sheetDismissFraction
    readonly property int touchLiftInterval: ThemeManager.tokens.motion.touchLiftInterval
    readonly property real touchLiftStepAsideDistance: ThemeManager.tokens.metrics.android.liftStepAsideDistance
    readonly property real androidRailFabSize: ThemeManager.tokens.metrics.android.railFabSize
    readonly property real androidAddRowHeight: ThemeManager.tokens.metrics.android.addRowHeight
    readonly property real androidTrackLabelsWidth: ThemeManager.tokens.metrics.android.trackLabelsWidth
    readonly property real androidPlayheadCentreWidth: ThemeManager.tokens.metrics.android.playheadCentreWidth
    readonly property real androidClipTrimHandleWidth: ThemeManager.tokens.metrics.android.clipTrimHandleWidth
    readonly property real androidClipEdgeMargin: ThemeManager.tokens.metrics.android.clipEdgeMargin
    readonly property real androidTrimHotspotExtra: ThemeManager.tokens.metrics.android.trimHotspotExtra
    readonly property real androidPreviewMaxScreenFraction: ThemeManager.tokens.metrics.android.previewMaxScreenFraction
    readonly property real androidPreviewMinFraction: ThemeManager.tokens.metrics.android.previewMinFraction
    readonly property real androidPagePadding: ThemeManager.tokens.metrics.android.pagePadding
    readonly property real androidChipHeight: ThemeManager.tokens.metrics.android.chipHeight
    readonly property real androidControlHeight: ThemeManager.tokens.metrics.android.controlHeight
    readonly property real androidIconButtonVisual: ThemeManager.tokens.metrics.android.iconButtonVisual
    readonly property real androidRowHeight: ThemeManager.tokens.metrics.android.rowHeight
    // Width of the label column on phone rows that put the label beside the control.
    readonly property real phoneLabelWidth: 88
    readonly property real androidMinTouchTarget: ThemeManager.tokens.metrics.android.minTouchTarget
    readonly property real androidTouchGap: ThemeManager.tokens.metrics.android.touchGap
    readonly property real androidLayoutCardWidth: ThemeManager.tokens.metrics.android.layoutCardWidth
    readonly property real androidLayoutCardHeight: ThemeManager.tokens.metrics.android.layoutCardHeight
    readonly property real androidHomeTileHeight: ThemeManager.tokens.metrics.android.homeTileHeight
    readonly property real androidHomeRecentCardWidth: ThemeManager.tokens.metrics.android.homeRecentCardWidth
    readonly property real androidHomeRecentCardHeight: ThemeManager.tokens.metrics.android.homeRecentCardHeight

    // --- Layout: window --------------------------------------------------------
    readonly property real windowMinimumWidth: ThemeManager.tokens.metrics.windowMinimumWidth
    readonly property real windowMinimumHeight: ThemeManager.tokens.metrics.windowMinimumHeight

    // --- Iconography (Lucide SVGs in resources/icons/; ISC-licensed, see
    // resources/licenses/LICENSE-lucide.txt) ------------------------------------
    // Values are Lucide icon file names (without .svg).
    // Typed so qmlsc compiles Theme.icons.<name> and qmllint reports an unknown icon. final:
    // qmlsc does not compile a lookup of a property a derived type could shadow.
    component IconSet: QtObject {
        final readonly property string scissors: "scissors"
        final readonly property string chevronsLeft: "chevrons-left"
        final readonly property string chevronsRightLeft: "chevrons-right-left"
        final readonly property string undo: "undo"
        final readonly property string redo: "redo"
        final readonly property string clipboardPaste: "clipboard-paste"
        final readonly property string copyPlus: "copy-plus"
        final readonly property string copy: "copy"
        final readonly property string trash: "trash-2"
        final readonly property string pipette: "pipette"
        final readonly property string snowflake: "snowflake"
        final readonly property string bookmark: "bookmark"
        final readonly property string repeat: "repeat"
        final readonly property string star: "star"
        final readonly property string layers: "layers"
        final readonly property string box: "box"
        final readonly property string split: "split"
        final readonly property string magnet: "magnet"
        final readonly property string link: "link"
        final readonly property string linkTwo: "link-2"
        final readonly property string unlink: "unlink-2"
        final readonly property string foldHorizontal: "fold-horizontal"
        final readonly property string zoomOut: "zoom-out"
        final readonly property string zoomIn: "zoom-in"
        final readonly property string zoomFit: "chevrons-left-right-ellipsis"
        final readonly property string gauge: "gauge"
        final readonly property string filePlay: "file-play"
        final readonly property string rabbit: "rabbit"
        final readonly property string play: "play"
        final readonly property string pause: "pause"
        final readonly property string stepBack: "step-back"
        final readonly property string stepForward: "step-forward"
        final readonly property string rewind: "rewind"
        final readonly property string fastForward: "fast-forward"
        final readonly property string skipBack: "skip-back"
        final readonly property string skipForward: "skip-forward"
        final readonly property string maximize: "maximize"
        final readonly property string group: "group"
        final readonly property string locateFixed: "locate-fixed"
        final readonly property string minimize: "minimize"
        final readonly property string folder: "folder"
        final readonly property string folderInput: "folder-input"
        final readonly property string folderOutput: "folder-output"
        final readonly property string headphones: "headphones"
        final readonly property string type: "type"
        final readonly property string smile: "smile"
        final readonly property string wand: "wand-sparkles"
        final readonly property string sparkles: "sparkles"
        final readonly property string asterism: "asterism"
        final readonly property string sliders: "sliders-horizontal"
        final readonly property string slidersVertical: "sliders-vertical"
        final readonly property string settings: "settings"
        final readonly property string upload: "upload"
        final readonly property string plus: "plus"
        final readonly property string minus: "minus"
        final readonly property string map: "map"
        final readonly property string dices: "dices"
        final readonly property string volumeHigh: "volume-2"
        final readonly property string volumeOff: "volume-off"
        final readonly property string eye: "eye"
        final readonly property string eyeOff: "eye-off"
        final readonly property string film: "film"
        final readonly property string panelBottomDashed: "panel-bottom-dashed"
        final readonly property string panelTop: "panel-top"
        final readonly property string video: "video"
        final readonly property string music: "music"
        final readonly property string audioLines: "audio-lines"
        final readonly property string mic: "mic"
        final readonly property string micOff: "mic-off"
        final readonly property string micVocal: "mic-vocal"
        final readonly property string image: "image"
        final readonly property string shapes: "shapes"
        final readonly property string chevronDown: "chevron-down"
        final readonly property string chevronUp: "chevron-up"
        final readonly property string chevronsUpDown: "chevrons-up-down"
        final readonly property string chevronsRight: "chevrons-right"
        final readonly property string x: "x"
        final readonly property string messageSquare: "message-square"
        final readonly property string messageCircle: "message-circle"
        final readonly property string mail: "mail"
        final readonly property string bookOpen: "book-open"
        final readonly property string help: "circle-help"
        final readonly property string externalLink: "external-link"
        final readonly property string moon: "moon"
        final readonly property string sun: "sun"
        final readonly property string grid: "grid-3x3"
        // The media bin's grid toggle; grid-3x3 above still marks the layout
        // pickers and the preview overlay's guide grid.
        final readonly property string layoutGrid: "layout-grid"
        final readonly property string list: "list"
        final readonly property string listTree: "list-tree"
        final readonly property string sortByName: "arrow-down-a-z"
        final readonly property string sortByKind: "tags"
        final readonly property string gripVertical: "grip-vertical"
        final readonly property string ellipsis: "ellipsis"
        final readonly property string save: "save"
        final readonly property string setStart: "arrow-left-to-line"
        final readonly property string setEnd: "arrow-right-to-line"
        // Timeline trim tools — vertical align marks read as “keep from here”.
        final readonly property string trimStart: "align-start-vertical"
        final readonly property string trimEnd: "align-end-vertical"
        final readonly property string blend: "blend"
        final readonly property string option: "option"
        final readonly property string keyboard: "keyboard"
        final readonly property string crop: "crop"
        final readonly property string diamondPlus: "diamond-plus"
        final readonly property string diamondMinus: "diamond-minus"
        final readonly property string mask: "square-dashed"
        final readonly property string puzzle: "puzzle"
        final readonly property string bug: "bug"
        final readonly property string bot: "bot"
        final readonly property string languages: "languages"
        final readonly property string shuffle: "shuffle"
        final readonly property string info: "info"
        // "package" is a reserved word, which QML rejects as a property name.
        final readonly property string packageIcon: "package"
        final readonly property string store: "store"
        final readonly property string gem: "gem"
        final readonly property string fileText: "file-text"

        // Status / feedback
        final readonly property string warning: "triangle-alert"
        final readonly property string success: "circle-check"
        final readonly property string error: "circle-x"
        final readonly property string spinner: "loader-circle"
        final readonly property string refresh: "refresh-cw"
        final readonly property string download: "download"
        final readonly property string bell: "bell"

        // Affordances
        final readonly property string reset: "rotate-ccw"
        final readonly property string search: "search"
        final readonly property string chevronRight: "chevron-right"
        final readonly property string chevronLeft: "chevron-left"
        final readonly property string check: "check"
        final readonly property string pencil: "pencil"
        final readonly property string spline: "spline"
        final readonly property string penTool: "pen-tool"
        final readonly property string clock: "clock"
        final readonly property string lock: "lock"
        final readonly property string lockOpen: "lock-open"
        final readonly property string moveHorizontal: "move-horizontal"
        final readonly property string move3d: "move-3d"
        final readonly property string rotate3d: "rotate-3d"
        final readonly property string scale3d: "scale-3d"
        final readonly property string fly: "helicopter"
        // CapCut-style select/pointer tool (exit cut modes)
        final readonly property string mousePointer: "mouse-pointer"

        // Text alignment
        final readonly property string alignLeft: "text-align-start"
        final readonly property string alignCenter: "text-align-center"
        final readonly property string alignRight: "text-align-end"
        // Lucide names these *-horizontal, but they are the correct valign glyphs.
        final readonly property string alignTop: "align-start-horizontal"
        final readonly property string alignMiddle: "align-center-horizontal"
        final readonly property string alignBottom: "align-end-horizontal"

        // Media
        final readonly property string captions: "captions"
        final readonly property string listVideo: "list-video"
        // Lane height on the phone edit strip: list + chevrons collapsing /
        // expanding, not foldVertical (those keys were never registered).
        final readonly property string listChevronsDownUp: "list-chevrons-down-up"
        final readonly property string listChevronsUpDown: "list-chevrons-up-down"
        final readonly property string smartphone: "smartphone"
        final readonly property string monitor: "monitor"
        final readonly property string square: "square"
        final readonly property string circle: "circle"
        final readonly property string pentagon: "pentagon"
        final readonly property string brush: "brush"
        final readonly property string lasso: "lasso"
        final readonly property string magicWand: "wand"
        final readonly property string crosshair: "crosshair"
        final readonly property string ratio: "ratio"

        // Brand marks (layout chooser)
        final readonly property string brandYoutube: "brand-youtube"
        final readonly property string brandInstagram: "brand-instagram"
        final readonly property string brandFacebook: "brand-facebook"
        final readonly property string brandTiktok: "brand-tiktok"
        final readonly property string brandSnapchat: "brand-snapchat"
        final readonly property string brandX: "brand-x"
        final readonly property string brandLinkedin: "brand-linkedin"
    }
    readonly property IconSet icons: IconSet {}
}
