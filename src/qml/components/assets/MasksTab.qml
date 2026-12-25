import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes
import QtQuick.Window
import Drift
// Masks tab. A mask is a Mask-kind adjustment clip on a nested lane, so adding one is the same
// gesture as adding an effect: drag a card onto a clip, or onto empty track space to mask
// everything that track shows over that span. Editing one is what the properties panel is for,
// and only ever with the mask clip itself selected.
Item {
    id: root

    // A mask landed on the timeline. The phone shell closes the sheet on this.
    signal added()

    // selectedClipData is not re-notified when the selection moves, so the binding has to be
    // poked by hand — the same dance the properties inspectors do.
    property int clipDataRevision: 0
    readonly property clipView clipData: {
        Reactive.dependsOn(clipDataRevision)
        return EditorState.selectedClipData
    }

    Connections {
        target: EditorState
        function onSelectionChanged() { root.clipDataRevision++ }
        function onSelectedClipDataChanged() { root.clipDataRevision++ }
        function onTracksChanged() { root.clipDataRevision++ }
        function onAssetFavoritesChanged() { root.favoritesTick++ }
    }

    readonly property string clipKind: clipData.kind
    // Audio has no picture to cut into, and text and subtitles are composited from their own
    // styling rather than a masked layer.
    readonly property bool hasVisualSelection: EditorState.selectedClip >= 0
                                               && clipKind !== "audio" && clipKind !== "text"
                                               && clipKind !== "subtitle"

    property int favoritesTick: 0
    readonly property var masks: {
        Reactive.dependsOn(favoritesTick)
        const all = EditorState.maskCatalog()
        const fav = all.filter(m => EditorState.isAssetFavorite("masks", m.id))
        return fav.concat(all.filter(m => !EditorState.isAssetFavorite("masks", m.id)))
    }

    function applyMask(maskId) {
        if (!root.hasVisualSelection)
            return
        EditorState.addMaskToClip(EditorState.selectedTrack, EditorState.selectedClip, maskId)
        root.added()
    }

    Column {
        anchors.fill: parent
        spacing: 0

        Text {
            id: tip
            width: parent.width - Theme.pagePadding * 2
            x: Theme.pagePadding
            topPadding: Theme.spacingSm
            bottomPadding: Theme.spacingSm
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: root.hasVisualSelection
                  ? qsTr("Click to apply to the selection, or drag onto a clip")
                  : qsTr("Select a clip, or drag a mask onto one")
            color: Theme.c.masksTab.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }

        // Segmentation needs a source clip and a prompting surface, so it stays a button that
        // acts on the selection and opens a window — it is the one mask you cannot drag.
        Column {
            id: segmentSection
            x: Theme.pagePadding
            width: parent.width - Theme.pagePadding * 2
            spacing: Theme.spacingSm

            // The models are addons, but either can equally come from a bundled models/ directory
            // or a DRIFT_*_MODEL_DIR override, so ask the engine rather than the addon registry.
            // That answer is not a binding, hence the reset below when an addon of either kind
            // appears.
            property bool segmentReady: EditorState.segmentation.available()
            property bool runtimeReady: Addons.runtimeAvailable()
            // Either cutout model unlocks the window, so the download prompt below points at
            // RVM — the smaller one — and SAM2 is offered separately as an extra capability.
            property bool hasSam2: EditorState.segmentation.backends().indexOf("sam2") >= 0

            Connections {
                target: Addons
                function onKindChanged(kind) {
                    if (kind === "sam2-model" || kind === "rvm-model") {
                        segmentSection.segmentReady = EditorState.segmentation.available()
                        segmentSection.hasSam2 = EditorState.segmentation.backends().indexOf("sam2") >= 0
                    } else if (kind === "onnxruntime") {
                        segmentSection.runtimeReady = Addons.runtimeAvailable()
                    }
                }
            }

            Text {
                width: parent.width
                text: qsTr("Subject")
                color: Theme.c.masksTab.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
            }

            ThemedButton {
                visible: segmentSection.segmentReady && segmentSection.runtimeReady
                width: parent.width
                text: qsTr("Remove background…")
                enabled: !EditorState.segmentation.running && (root.clipKind === "video" || root.clipKind === "image")
                tooltip: root.clipKind === "video" || root.clipKind === "image"
                         ? qsTr("Trace the subject and pin the result as a mask layer")
                         : qsTr("Select a video or image clip first")
                onClicked: {
                    if (!ShellBridge.phoneShell) {
                        ShellBridge.goDeeper({ panel: "masking", tool: "ai" })
                        return
                    }
                    const data = EditorState.selectedClipData
                    ShellBridge.main.openSegmentation(
                        EditorState.selectedTrack, EditorState.selectedClip,
                        data.start, data.duration)
                }
            }

            ThemedButton {
                visible: !segmentSection.segmentReady || !segmentSection.runtimeReady
                width: parent.width
                text: segmentSection.runtimeReady
                      ? qsTr("Download people cutout (about 20 MB)")
                      : qsTr("Install AI engine first")
                variant: "primary"
                onClicked: ShellBridge.main.openAddonManager(
                    segmentSection.runtimeReady ? "rvm-model" : "onnxruntime")
            }

            // Offered separately once people cutout works: clicking a specific subject is a
            // different capability, not a better version of the same one, and it is ten times
            // the download.
            ThemedButton {
                visible: segmentSection.segmentReady && segmentSection.runtimeReady
                         && !segmentSection.hasSam2
                width: parent.width
                variant: "secondary"
                text: qsTr("Add click-to-pick cutout (about 190 MB)")
                onClicked: ShellBridge.main.openAddonManager("sam2-model")
            }

            ThemedButton {
                width: parent.width
                variant: "secondary"
                text: qsTr("Image or video as mask…")
                enabled: root.hasVisualSelection
                tooltip: qsTr("Use a file's own pixels as the coverage map")
                onClicked: {
                    const url = FileDialogs.openFile(
                        qsTr("Choose a mask image or video"),
                        [FileDialogs.extensionFilter(qsTr("Media files (%1)"),
                                                     ["png", "jpg", "jpeg", "webp", "heic", "heif", "avif", "tif",
                                                      "tiff", "bmp", "gif", "mp4", "mov", "mkv", "webm"]),
                         qsTr("All files (*)")])
                    if (!url || url.toString() === "")
                        return
                    EditorState.addMediaMaskToClip(EditorState.selectedTrack,
                                                   EditorState.selectedClip, url)
                    root.added()
                }
            }
        }

        Item {
            width: 1
            height: Theme.spacingLg
        }

        Flickable {
            width: parent.width
            height: Math.max(0, parent.height - tip.height - segmentSection.height
                             - Theme.spacingLg)
            contentHeight: maskGrid.height + Theme.pagePadding * 2
            clip: true
            acceptedButtons: Theme.touchUi ? Qt.LeftButton : Qt.NoButton
            ScrollBar.vertical: AppScrollBar { }

            Grid {
                id: maskGrid
                x: Theme.pagePadding
                y: Theme.pagePadding
                width: parent.width - Theme.pagePadding * 2
                // Columns fill the width: rounded to the nearest count at the nominal card size,
                // the cards stretched or squeezed to take up the slack.
                columns: Math.max(1, Math.round((width + Theme.assetCardGap) / (Theme.assetCardWidth + Theme.assetCardGap)))
                readonly property real cardSize: Math.floor((width + Theme.assetCardGap) / columns) - Theme.assetCardGap
                columnSpacing: Theme.assetCardGap
                rowSpacing: Theme.assetCardGap

                Repeater {
                    model: root.masks
                    delegate: MaskPresetCard {
                        cardSize: maskGrid.cardSize
                        hasVisualSelection: root.hasVisualSelection
                        onApplyRequested: (maskId) => root.applyMask(maskId)
                    }
                }
            }
        }
    }
}
