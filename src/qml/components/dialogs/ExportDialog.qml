import QtQuick
import QtQuick.Controls.Basic
import Drift

ThemedDialog {
    id: root

    // Combo and tag fields live in the section components. These aliases keep
    // syncComboIndices() and buildSettings() addressing them by the same names.
    property alias frameRateCombo: videoSection.frameRateCombo
    property alias gifFrameRateCombo: gifSection.gifFrameRateCombo
    property alias videoCodecCombo: videoSection.videoCodecCombo
    property alias audioCodecCombo: videoSection.audioCodecCombo
    property alias audioBitrateCombo: videoSection.audioBitrateCombo
    property alias presetCombo: videoSection.presetCombo
    property alias audioOnlyCodecCombo: audioSection.audioOnlyCodecCombo
    property alias audioOnlyBitrateCombo: audioSection.audioOnlyBitrateCombo
    property alias tagTitleField: audioSection.tagTitleField
    property alias tagArtistField: audioSection.tagArtistField
    property alias tagAlbumField: audioSection.tagAlbumField
    property alias tagCommentField: audioSection.tagCommentField

    title: qsTr("Export")
    acceptText: qsTr("Export")
    preferredWidth: Theme.dialogWidthLg

    property string exportMode: "video" // "video" | "audio" | "gif"
    property string scaleId: "source"
    property int targetHeight: 0
    property int videoBitrateKbps: 12000
    property string videoCodecId: "h264"
    property string rateControl: "crf"
    property int crf: 18
    property string videoPreset: "medium"
    property string audioCodecId: "aac"
    property int audioBitrateKbps: 192
    property bool advancedOpen: false
    property bool exportWorkAreaOnly: false
    property bool useBakes: true
    property bool embedChapters: true
    property var staleBakes: []
    // The timeline to render: "" is the main one. The open timeline's work area and the main
    // timeline's bakes only apply to those timelines.
    property string sequenceId: ""
    property var timelineChoices: []
    readonly property bool exportsOpenTimeline: sequenceId === EditorState.activeSequenceId
    readonly property bool exportsMainTimeline: sequenceId === ""

    // Export frame rate. fpsNum 0 means "follow the project fps". Rational so the
    // NTSC rates (30000/1001 and friends) survive the round-trip.
    property string frameRateId: "project"
    property int fpsNum: 0
    property int fpsDen: 1
    property var frameRateOptions: []
    readonly property bool frameRateCustom: frameRateId === "custom"

    // Bitrate combo: preset kbps values, or "custom"
    property string audioBitrateChoice: "192"
    readonly property var audioBitratePresets: [96, 128, 160, 192, 256, 320]
    readonly property var audioBitrateModel: [
        { label: qsTr("96 kbps"), value: "96" },
        { label: qsTr("128 kbps"), value: "128" },
        { label: qsTr("160 kbps"), value: "160" },
        { label: qsTr("192 kbps"), value: "192" },
        { label: qsTr("256 kbps"), value: "256" },
        { label: qsTr("320 kbps"), value: "320" },
        { label: qsTr("Custom"), value: "custom" }
    ]

    property var videoCodecs: []
    property var audioCodecs: []
    property var scaleOptions: []
    property var currentVideoCodec: ({})
    property var currentAudioCodec: ({})

    readonly property bool videoLossless: !!(currentVideoCodec && currentVideoCodec.lossless)
    readonly property bool videoHasAlpha: !!(currentVideoCodec && currentVideoCodec.hasAlpha)
    readonly property bool videoSupportsCrf: !!(currentVideoCodec && currentVideoCodec.supportsCrf)
    readonly property bool videoSupportsBitrate: !!(currentVideoCodec && currentVideoCodec.supportsBitrate)
    readonly property bool videoSupportsPreset: !!(currentVideoCodec && currentVideoCodec.supportsPreset)
    readonly property var videoPresetList: (currentVideoCodec && currentVideoCodec.presets) ? currentVideoCodec.presets : []
    readonly property bool audioLossless: !!(currentAudioCodec && currentAudioCodec.lossless)
    readonly property bool isAudioOnly: exportMode === "audio"
    readonly property bool isGifExport: exportMode === "gif"

    function codecById(list, id) {
        for (var i = 0; i < list.length; ++i) {
            if (list[i].id === id)
                return list[i]
        }
        return null
    }

    function firstAvailableId(list, preferred) {
        var pref = codecById(list, preferred)
        if (pref && pref.available)
            return preferred
        for (var i = 0; i < list.length; ++i) {
            if (list[i].available)
                return list[i].id
        }
        return preferred
    }

    // Catalog from the engine plus a Custom… escape hatch for rates not listed.
    readonly property var frameRateModel: {
        var list = []
        for (var i = 0; i < frameRateOptions.length; ++i)
            list.push(frameRateOptions[i])
        list.push({ id: "custom", label: qsTr("Custom…"), fpsNum: 0, fpsDen: 1 })
        return list
    }

    // Picks the catalog entry matching num/den, else "custom" for a hand-typed rate.
    function frameRateIdFor(num, den) {
        if (!(num > 0) || !(den > 0))
            return "project"
        for (var i = 0; i < frameRateOptions.length; ++i) {
            var o = frameRateOptions[i]
            if (o.fpsNum === num && o.fpsDen === den)
                return o.id
        }
        return "custom"
    }

    function applyFrameRateChoice(entry) {
        if (!entry)
            return
        frameRateId = entry.id
        if (entry.id === "custom") {
            // Keep whatever rate was showing; only fall back when following the project.
            if (!(fpsNum > 0)) {
                fpsNum = EditorState.projectFile.projectFps
                fpsDen = 1
            }
        } else {
            fpsNum = entry.fpsNum
            fpsDen = entry.fpsDen
        }
    }

    function syncAudioBitrateChoice() {
        var s = String(audioBitrateKbps)
        for (var i = 0; i < audioBitratePresets.length; ++i) {
            if (audioBitratePresets[i] === audioBitrateKbps) {
                audioBitrateChoice = s
                return
            }
        }
        audioBitrateChoice = "custom"
    }

    function applyAudioBitrateChoice(choice) {
        audioBitrateChoice = choice
        if (choice !== "custom") {
            var n = parseInt(choice, 10)
            if (!isNaN(n))
                audioBitrateKbps = n
        }
    }

    function refreshCodecMeta() {
        currentVideoCodec = codecById(videoCodecs, videoCodecId) || {}
        currentAudioCodec = codecById(audioCodecs, audioCodecId) || {}
        if (videoLossless)
            rateControl = "crf"
        else if (!videoSupportsCrf && videoSupportsBitrate)
            rateControl = "bitrate"
        else if (videoSupportsCrf && rateControl !== "bitrate")
            rateControl = "crf"
    }

    function applyVideoCodecDefaults(codec) {
        if (!codec)
            return
        crf = codec.defaultCrf
        if (codec.defaultPreset)
            videoPreset = codec.defaultPreset
        if (codec.lossless)
            rateControl = "crf"
        else if (!codec.supportsCrf && codec.supportsBitrate)
            rateControl = "bitrate"
        else if (codec.supportsCrf)
            rateControl = "crf"
    }

    function formatWorkAreaTime(seconds) {
        const clamped = Math.max(0, seconds)
        const m = Math.floor(clamped / 60)
        const s = clamped - m * 60
        const whole = Math.floor(s)
        const frac = Math.floor((s - whole) * 100)
        return String(m).padStart(2, "0") + ":" + String(whole).padStart(2, "0") + "."
               + String(frac).padStart(2, "0")
    }

    function applyGifDefaults() {
        if (!(fpsNum > 0) || frameRateId === "project") {
            fpsNum = 15
            fpsDen = 1
            frameRateId = frameRateIdFor(15, 1)
        }
        if (EditorState.workAreaActive)
            exportWorkAreaOnly = true
    }

    function openDialog() {
        videoCodecs = EditorState.exportVideoCodecs()
        audioCodecs = EditorState.exportAudioCodecs()
        scaleOptions = EditorState.exportScaleOptions()
        frameRateOptions = EditorState.exportFrameRateOptions()
        timelineChoices = EditorState.exportTimelineChoices()
        sequenceId = EditorState.activeSequenceId

        var defaults = EditorState.exportDefaultSettings()
        var remembered = EditorState.lastExportSettings()
        var hasRemembered = EditorState.hasLastExportSettings()
        var src = hasRemembered ? remembered : defaults

        // Always open on Video unless the last export was audio-only or GIF.
        exportMode = hasRemembered && src.gifExport ? "gif"
                : hasRemembered && src.audioOnly ? "audio" : "video"
        videoCodecId = firstAvailableId(videoCodecs, src.videoCodecId || defaults.videoCodecId || "h264")
        audioCodecId = firstAvailableId(audioCodecs, src.audioCodecId || defaults.audioCodecId || "aac")
        rateControl = src.rateControl || defaults.rateControl || "crf"
        crf = src.crf
        if (videoCodecId === "h264")
            crf = Math.max(1, crf)
        videoBitrateKbps = src.videoBitrateKbps || defaults.videoBitrateKbps || 12000
        videoPreset = src.videoPreset || defaults.videoPreset || "medium"
        audioBitrateKbps = src.audioBitrateKbps || defaults.audioBitrateKbps || 192

        // Older builds saved x264 CRF 0 with a prohibitively slow preset.
        // Some builds already clamped that value to 1, so migrate both legacy
        // combinations to the fast, usable default encoder and quality.
        if (hasRemembered && src.videoCodecId === "h264"
                && src.rateControl === "crf" && Number(src.crf) <= 1
                && (src.videoPreset === "veryslow" || src.videoPreset === "placebo")) {
            videoCodecId = firstAvailableId(videoCodecs, defaults.videoCodecId)
            applyVideoCodecDefaults(codecById(videoCodecs, videoCodecId))
        }
        syncAudioBitrateChoice()

        var restoredNum = src.fpsNum
        var restoredDen = src.fpsDen
        if (!(restoredNum > 0) || !(restoredDen > 0)) {
            restoredNum = 0
            restoredDen = 1
        }
        fpsNum = restoredNum
        fpsDen = restoredDen
        frameRateId = frameRateIdFor(restoredNum, restoredDen)
        if (exportMode === "gif")
            applyGifDefaults()

        advancedOpen = false
        exportWorkAreaOnly = EditorState.workAreaActive
                && (remembered.exportWorkAreaOnly === true)
        embedChapters = remembered.embedChapters

        var meta = EditorState.projectFile.projectMetadata
        tagTitleField.text = meta.title || EditorState.projectFile.projectName || ""
        tagArtistField.text = meta.author || ""
        tagAlbumField.text = ""
        tagCommentField.text = meta.description || ""

        var restoredScale = false
        if (hasRemembered && src.scaleId && scaleOptions.length > 0) {
            for (var i = 0; i < scaleOptions.length; ++i) {
                if (scaleOptions[i].id === src.scaleId) {
                    scaleId = scaleOptions[i].id
                    targetHeight = scaleOptions[i].targetHeight
                    restoredScale = true
                    break
                }
            }
        }
        if (!restoredScale) {
            if (scaleOptions.length > 0) {
                scaleId = scaleOptions[0].id
                targetHeight = scaleOptions[0].targetHeight
                if (!hasRemembered && scaleOptions[0].videoBitrateKbps)
                    videoBitrateKbps = scaleOptions[0].videoBitrateKbps
            } else {
                scaleId = "source"
                targetHeight = 0
            }
        }

        // Codec catalog defaults only on a fresh dialog — otherwise they wipe the remembered CRF.
        if (!hasRemembered)
            applyVideoCodecDefaults(codecById(videoCodecs, videoCodecId))
        refreshCodecMeta()
        syncComboIndices()
        open()
    }

    function openAudioOnly() {
        openDialog()
        exportMode = "audio"
        syncComboIndices()
    }

    function syncComboIndices() {
        timelineCombo.currentIndex = Math.max(0, timelineCombo.indexOfValue(sequenceId))
        if (frameRateCombo)
            frameRateCombo.currentIndex = Math.max(0, frameRateCombo.indexOfValue(frameRateId))
        if (gifFrameRateCombo)
            gifFrameRateCombo.currentIndex = Math.max(0, gifFrameRateCombo.indexOfValue(frameRateId))
        if (videoCodecCombo)
            videoCodecCombo.currentIndex = Math.max(0, videoCodecCombo.indexOfValue(videoCodecId))
        if (audioCodecCombo)
            audioCodecCombo.currentIndex = Math.max(0, audioCodecCombo.indexOfValue(audioCodecId))
        if (audioOnlyCodecCombo)
            audioOnlyCodecCombo.currentIndex = Math.max(0, audioOnlyCodecCombo.indexOfValue(audioCodecId))
        if (audioBitrateCombo)
            audioBitrateCombo.currentIndex = Math.max(0, audioBitrateCombo.indexOfValue(audioBitrateChoice))
        if (audioOnlyBitrateCombo)
            audioOnlyBitrateCombo.currentIndex = Math.max(0, audioOnlyBitrateCombo.indexOfValue(audioBitrateChoice))
        if (videoSupportsPreset && videoPresetList.length > 0 && presetCombo) {
            var pi = videoPresetList.indexOf(videoPreset)
            presetCombo.currentIndex = pi >= 0 ? pi : Math.max(0, videoPresetList.indexOf(
                                                                   currentVideoCodec.defaultPreset || ""))
            if (presetCombo.currentIndex >= 0 && presetCombo.currentIndex < videoPresetList.length)
                videoPreset = videoPresetList[presetCombo.currentIndex]
        }
    }

    function buildSettings() {
        var s = {
            "scaleId": scaleId,
            "targetHeight": targetHeight,
            "fpsNum": isAudioOnly ? 0 : fpsNum,
            "fpsDen": isAudioOnly ? 1 : fpsDen,
            "videoCodecId": videoCodecId,
            "rateControl": videoLossless ? "crf" : rateControl,
            "crf": crf,
            "videoBitrateKbps": videoBitrateKbps,
            "videoPreset": videoPreset,
            "audioCodecId": audioCodecId,
            "audioBitrateKbps": audioBitrateKbps,
            "audioOnly": isAudioOnly,
            "gifExport": isGifExport,
            "exportWorkAreaOnly": exportWorkAreaOnly && EditorState.workAreaActive && exportsOpenTimeline,
            "bakes": useBakes ? "all" : "none",
            "embedChapters": embedChapters && !isGifExport,
            "sequenceId": sequenceId
        }
        if (s.exportWorkAreaOnly) {
            s.startUs = Math.round(EditorState.workAreaInSeconds * 1000000)
            s.endUs = Math.round(EditorState.workAreaOutSeconds * 1000000)
        }
        if (isAudioOnly) {
            if (tagTitleField.text.length)
                s.metadataTitle = tagTitleField.text
            if (tagArtistField.text.length)
                s.metadataArtist = tagArtistField.text
            if (tagAlbumField.text.length)
                s.metadataAlbum = tagAlbumField.text
            if (tagCommentField.text.length)
                s.metadataComment = tagCommentField.text
        }
        return s
    }

    // `next` runs once the 3D scene code the export needs may run; "Not now" drops it.
    property var sceneCodeNext: null
    function withSceneCode(next) {
        if (EditorState.exportNeedsSceneCode(buildSettings())) {
            sceneCodeNext = next
            sceneCodeDialog.open()
            return
        }
        next()
    }

    onAccepted: withSceneCode(checkBakes)

    function checkBakes() {
        if (useBakes && exportsMainTimeline && !isAudioOnly && !isGifExport) {
            const wholeRange = !(exportWorkAreaOnly && EditorState.workAreaActive && exportsOpenTimeline)
            staleBakes = EditorState.bakes.staleBakesIn(
                wholeRange ? 0 : EditorState.workAreaInSeconds,
                wholeRange ? EditorState.durationSeconds : EditorState.workAreaOutSeconds)
            if (staleBakes.length > 0) {
                staleBakesDialog.open()
                return
            }
        }
        startExport("all")
    }

    function pickOutput() {
        var container = isGifExport ? "gif"
                : isAudioOnly
                  ? EditorState.exportPreferredAudioOnlyContainer(audioCodecId)
                  : EditorState.exportPreferredContainer(videoCodecId, audioCodecId)
        var filters = EditorState.exportSaveFilters(container, isAudioOnly)
        var suffix = EditorState.exportDefaultSuffix(container, isAudioOnly)
        var dialogTitle = isGifExport ? qsTr("Export GIF")
                : isAudioOnly ? qsTr("Export Audio") : qsTr("Export Video")
        // SAF offers no overwrite, so a repeated default name would only ever pick up " (1)".
        var suggestedName = Qt.platform.os === "android"
                ? EditorState.projectFile.projectName + " " + Qt.formatDateTime(new Date(), "yyyyMMdd_HHmmss")
                : EditorState.projectFile.projectName
        return FileDialogs.saveFile(dialogTitle, filters,
                                    suggestedName, suffix,
                                    EditorState.lastExportFolder())
    }

    function startExport(bakeMode) {
        var url = pickOutput()
        if (url != "") {
            const settings = buildSettings()
            settings.bakes = useBakes ? bakeMode : "none"
            EditorState.exportWithSettings(url, settings)
            Toasts.info(qsTr("Export started…"))
        } else {
            Toasts.info(qsTr("Export cancelled."))
        }
    }

    // Queued renders use the editor's frozen copy of the project, so the dialog can close at once.
    function queueExport(target) {
        var url = pickOutput()
        if (url == "")
            return
        const jobId = RenderQueue.addCurrent(url, buildSettings(), target)
        if (jobId === "")
            return
        Toasts.info(target === "farm" ? qsTr("Sent to the render farm")
                    : RenderQueue.autoStart ? qsTr("Added to the render queue")
                    : qsTr("Added to the render queue. Press Start there to render it."))
        root.close()
    }

    function queueChapters(target) {
        const dirUrl = FileDialogs.openDirectory(qsTr("Choose folder for chapter clips"),
                                                 EditorState.lastExportFolder())
        if (!dirUrl || dirUrl.toString().length === 0)
            return
        const res = RenderQueue.addChapterBatch(dirUrl, buildSettings(), target)
        if (res.error && res.error.length > 0) {
            Toasts.warning(res.error)
            return
        }
        Toasts.info(qsTr("Queued %n chapter(s) to the render queue", "", res.queued))
        root.close()
    }

    readonly property bool queueAvailable: Qt.platform.os !== "android" && Qt.platform.os !== "wasm"
    extraButtons: {
        if (!queueAvailable)
            return []
        const buttons = [{ id: "queue", text: qsTr("Add to queue") }]
        if (EditorState.bookmarks.length > 0)
            buttons.push({ id: "queue_chapters", text: qsTr("Queue chapters…") })
        if (RenderFarm.running)
            buttons.push({ id: "farm", text: qsTr("Send to farm") })
        return buttons
    }
    onExtraClicked: (id) => {
        if (id === "queue_chapters")
            withSceneCode(() => queueChapters("local"))
        else
            withSceneCode(() => queueExport(id === "farm" ? "farm" : "local"))
    }

    ThemedDialog {
        id: sceneCodeDialog
        title: qsTr("3D scenes are waiting for permission")
        preferredWidth: Theme.dialogWidthSm
        showFooter: false
        acceptOnReturn: false

        contentItem: Column {
            width: parent ? parent.width : Theme.dialogWidthSm
            spacing: Theme.spacingXl

            ThemedLabel {
                width: parent.width
                size: "sm"
                tone: "default"
                text: qsTr("This project contains 3D scene code that hasn’t run on this device, and the export would miss those scenes. Run it only if you trust where the project came from.")
            }

            Flow {
                width: parent.width
                spacing: Theme.spacingMd

                ThemedButton {
                    variant: "primary"
                    text: qsTr("Run scene code")
                    onClicked: {
                        sceneCodeDialog.close()
                        EditorState.projectFile.acceptSceneCode()
                        root.sceneCodeNext()
                    }
                }
                ThemedButton {
                    variant: "ghost"
                    text: qsTr("Not now")
                    onClicked: sceneCodeDialog.close()
                }
            }
        }
    }

    ThemedDialog {
        id: staleBakesDialog
        title: qsTr("Some pre-rendered sections are out of date")
        preferredWidth: Theme.dialogWidthSm
        showFooter: false
        acceptOnReturn: false

        contentItem: Column {
            width: parent ? parent.width : Theme.dialogWidthSm
            spacing: Theme.spacingXl

            ThemedLabel {
                width: parent.width
                size: "sm"
                tone: "default"
                text: qsTr("%n pre-rendered section(s) no longer match your edits. Exporting them as is uses the old pictures.", "",
                           root.staleBakes.length)
            }

            Flow {
                width: parent.width
                spacing: Theme.spacingMd

                ThemedButton {
                    variant: "primary"
                    text: qsTr("Re-render first")
                    onClicked: {
                        staleBakesDialog.close()
                        EditorState.bakes.rebakeAllStale()
                        Toasts.info(qsTr("Re-baking. Export again when it finishes."))
                    }
                }
                ThemedButton {
                    text: qsTr("Render them live")
                    onClicked: {
                        staleBakesDialog.close()
                        root.startExport("fresh")
                    }
                }
                ThemedButton {
                    text: qsTr("Export as is")
                    onClicked: {
                        staleBakesDialog.close()
                        root.startExport("all")
                    }
                }
                ThemedButton {
                    variant: "ghost"
                    text: qsTr("Cancel")
                    onClicked: staleBakesDialog.close()
                }
            }
        }
    }

    // With Advanced open this content is ~800px tall against a 560px minimum
    // window height, so it has to scroll: unscrolled, the dialog overflowed the
    // window and took the Export/Cancel buttons off-screen with it.
    contentItem: Flickable {
        id: contentFlick
        width: parent ? parent.width : Theme.dialogWidthLg
        implicitHeight: Math.min(exportColumn.height, root.availableContentHeight)
        contentWidth: width
        contentHeight: exportColumn.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // Bumped by ThemedSlider while a handle is dragged, so the dialog
        // doesn't steal the drag.
        property int dragLocks: 0
        interactive: contentHeight > height && dragLocks === 0
        ScrollBar.vertical: AppScrollBar {
            policy: contentFlick.contentHeight > contentFlick.height && !(Theme.touchInput && Theme.compact)
                    ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
        }

        Column {
            id: exportColumn
            spacing: Theme.spacingXl
            width: contentFlick.width

            ExportDialogModeBar { dialog: root }

            Column {
                width: parent.width
                spacing: Theme.spacingSm
                visible: root.timelineChoices.length > 1

                ThemedLabel {
                    text: qsTr("Timeline")
                }

                ThemedComboBox {
                    id: timelineCombo
                    width: parent.width
                    textRole: "name"
                    valueRole: "id"
                    model: root.timelineChoices
                    onActivated: function (index) {
                        root.sequenceId = root.timelineChoices[index].id
                    }
                }
            }

            ExportDialogWorkAreaCheck {
                dialog: root
                enabled: root.exportsOpenTimeline
            }

            ThemedCheckBox {
                width: parent.width
                visible: !root.isGifExport && EditorState.bookmarks.length > 0
                text: qsTr("Embed %n bookmark(s) as chapters", "", EditorState.bookmarks.length)
                checked: root.embedChapters
                tooltip: qsTr("Write timeline bookmarks into the exported file as container chapters")
                onToggled: root.embedChapters = checked
            }

            ThemedCheckBox {
                width: parent.width
                visible: root.exportMode === "video" && EditorState.bakes.bakes.length > 0
                enabled: root.exportsMainTimeline
                text: qsTr("Use pre-rendered sections")
                checked: root.useBakes
                tooltip: qsTr("Read pre-rendered ranges instead of compositing them again")
                onToggled: root.useBakes = checked
            }

            ExportDialogSpatialRow {
                available: !root.isGifExport
            }

            ExportDialogVideoSection {
                id: videoSection
                dialog: root
            }

            ExportDialogGifSection {
                id: gifSection
                dialog: root
            }

            ExportDialogAudioSection {
                id: audioSection
                dialog: root
            }

            ExportDialogSizeEstimate {
                width: parent.width
                dialog: root
            }
        }
    }
}
