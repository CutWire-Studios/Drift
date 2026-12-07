import QtQuick
import QtQuick.Window
import Drift

// Multicam punching surface: every camera at the current time, side by side. Clicks and number
// keys recut a staged copy of the selected clips; the live timeline is untouched until Save.
//
// This window holds no state of its own. Playhead, transport and the staged program all bind
// onto the EditorState singleton the main window uses.
ToolWindow {
    id: root

    width: 1180
    height: 760
    minimumWidth: 720
    minimumHeight: 520
    title: qsTr("Multicam")
    color: Theme.c.multicamWindow.background

    readonly property list<multicamAngleView> angles: EditorState.multicamAngles
    readonly property real currentSeconds: EditorState.playheadSeconds
    readonly property real durationSeconds: EditorState.durationSeconds

    readonly property int projectFps: {
        void EditorState.tracksRevision
        const fps = EditorState.projectFile.projectFps()
        return fps > 0 ? fps : 30
    }

    // Same shape as the preview panel's readout, so the two windows never disagree about what
    // time it is.
    function formatTimecode(seconds) {
        const fps = root.projectFps
        const totalFrames = Math.round(seconds * fps)
        const h = Math.floor(totalFrames / (fps * 3600))
        const m = Math.floor(totalFrames / (fps * 60)) % 60
        const s = Math.floor(totalFrames / fps) % 60
        const f = totalFrames % fps
        function pad(n) { return n.toString().padStart(2, "0") }
        return pad(h) + ":" + pad(m) + ":" + pad(s) + ":" + pad(f)
    }

    function openSession() {
        if (!EditorState.beginMulticamSession())
            return
        root.show()
        root.raise()
        root.requestActivate()
    }

    function commitAndClose(saveFn) {
        saveFn()
        root.close()
    }

    // Tile decoding costs a decode per angle per refresh, so it stops with the window rather
    // than running on behind it. Save already ended the session; a second call is a no-op.
    onClosing: EditorState.endMulticamSession()

    // Number keys and the numpad switch angles by default, the way a vision mixer's bus does, from
    // the multicam scope of the keymap. WindowShortcut context (the default) keeps them out of the
    // main window, where digits mean nothing yet.
    Repeater {
        model: 9
        Item {
            id: keyHost
            required property int index
            width: 0
            height: 0
            Shortcut {
                sequences: Theme.shortcutSequences("multicam.angle" + String(keyHost.index + 1))
                enabled: keyHost.index < root.angles.length
                onActivated: EditorState.switchMulticamAngle(keyHost.index)
            }
        }
    }

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingLg
        spacing: Theme.spacingLg

        // ----- Header ------------------------------------------------------------------------
        Item {
            id: header
            width: parent.width
            height: Theme.controlHeight

            ThemedLabel {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Pick the camera. Cuts stay staged until you save.")
                size: "sm"
                tone: "muted"
            }
        }

        // ----- Angle grid + program monitor -------------------------------------------------
        Row {
            id: body
            width: parent.width
            height: parent.height - header.height - transport.height - footer.height - Theme.spacingLg * 3
            spacing: Theme.spacingLg

            Item {
                id: gridPane
                width: (parent.width - Theme.spacingLg) * 0.62
                height: parent.height

                // Two different situations, and they need different answers: an empty timeline
                // can be scaffolded from the media bin in one click, but once there are clips the
                // arrangement is the user's and all this can do is say what it is looking for.
                EmptyState {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - Theme.spacing3xl, 340)
                    visible: root.angles.length === 0
                    glyph: Theme.icons.grid
                    title: EditorState.multicamCanSetUp
                           ? qsTr("Ready to set up")
                           : qsTr("No angles to switch between")
                    hint: EditorState.multicamCanSetUp
                          ? qsTr("Your imported videos will go on a track each, stacked so the top camera is the program.")
                          : qsTr("Select at least two video clips on different tracks, then open Multicam again.")
                    actionText: EditorState.multicamCanSetUp ? qsTr("Set up from my media") : ""
                    actionVariant: "primary"
                    onActionTriggered: EditorState.setUpMulticamFromAssets()
                }

                Grid {
                    id: angleGrid
                    anchors.fill: parent
                    visible: root.angles.length > 0
                    spacing: Theme.spacingMd
                    // Keeps tiles roughly square-ish however many cameras there are: 1 wide for
                    // one angle, 2 wide up to four, 3 wide beyond that.
                    columns: root.angles.length <= 1 ? 1 : (root.angles.length <= 4 ? 2 : 3)

                    readonly property int rowsCount: Math.max(1, Math.ceil(root.angles.length / columns))
                    readonly property real cellWidth:
                        Math.max(1, (width - spacing * (columns - 1)) / columns)
                    readonly property real cellHeight:
                        Math.max(1, (height - spacing * (rowsCount - 1)) / rowsCount)

                    Repeater {
                        model: root.angles

                        MulticamAngleTile {
                            cellWidth: angleGrid.cellWidth
                            cellHeight: angleGrid.cellHeight
                        }
                    }
                }
            }

            // Program monitor — the very texture the main preview is showing, wrapped again
            // rather than composited a second time.
            Rectangle {
                id: programPane
                width: body.width - gridPane.width - Theme.spacingLg
                height: parent.height
                color: Theme.c.multicamWindow.programBackground
                radius: Theme.c.multicamWindow.programRadius
                border.width: Theme.c.multicamWindow.programBorderWidth
                border.color: Theme.c.multicamWindow.programBorder
                clip: true

                PreviewItem {
                    id: programPreview
                    anchors.fill: parent
                    anchors.margins: Theme.spacingXs
                    // Deliberately does not call setPreviewRenderSize: the compositor renders one
                    // frame for the whole app, and its size belongs to the main preview panel.
                }

                Connections {
                    target: EditorState.playback
                    function onCurrentFrameChanged() {
                        programPreview.textureSize = EditorState.playback.previewTextureSize
                        programPreview.textureId = EditorState.playback.previewTextureId
                    programPreview.image = EditorState.playback.previewImage
                        programPreview.image = EditorState.playback.previewImage
                    }
                }

                Component.onCompleted: {
                    programPreview.textureSize = EditorState.playback.previewTextureSize
                    programPreview.textureId = EditorState.playback.previewTextureId
                    programPreview.image = EditorState.playback.previewImage
                }

                ThemedLabel {
                    anchors.centerIn: parent
                    visible: !EditorState.playback.hasFrame
                             && EditorState.playback.gpuCompositorReady
                    text: qsTr("No clip at the current time")
                }

                // Same distinction as the main preview: no frame anywhere means the
                // GPU renderer never came up, not that the timeline is empty here.
                ThemedLabel {
                    anchors.centerIn: parent
                    visible: EditorState.playback.gpuCompositorStatus !== "unknown"
                             && !EditorState.playback.gpuCompositorReady
                    text: qsTr("GPU preview unavailable — see Help → Debug info")
                }

                MulticamProgramBadge { }
            }
        }

        // ----- Transport + program lane -----------------------------------------------------
        Column {
            id: transport
            width: parent.width
            height: transportRow.height + laneStrip.height + Theme.spacingSm
            spacing: Theme.spacingSm

            Row {
                id: transportRow
                width: parent.width
                height: Theme.controlHeight
                spacing: Theme.spacingSm

                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: Theme.icons.stepBack
                    tooltip: qsTr("Previous frame")
                    onClicked: EditorState.stepFrames(-1)
                }

                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: EditorState.playing ? Theme.icons.pause : Theme.icons.play
                    tooltip: EditorState.playing ? qsTr("Pause") : qsTr("Play")
                    onClicked: EditorState.togglePlayback()
                }

                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: Theme.icons.stepForward
                    tooltip: qsTr("Next frame")
                    onClicked: EditorState.stepFrames(1)
                }

                MulticamTimecodeLabel {
                    textValue: root.formatTimecode(root.currentSeconds) + "  /  "
                               + root.formatTimecode(root.durationSeconds)
                }

                ThemedSlider {
                    id: scrubSlider
                    label: qsTr("Seek")
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(80, transportRow.width - Theme.iconButtonSize * 3
                                    - 200 - Theme.spacingSm * 5)
                    from: 0
                    // Never a zero-width range: an empty project would make the handle jump.
                    to: Math.max(0.001, root.durationSeconds)
                    valueFormatter: function (v) { return root.formatTimecode(v) }

                    onMoved: EditorState.playheadSeconds = value

                    // Dragging assigns `value` directly, which would clobber a plain binding.
                    // Reasserting only while released lets playback drive the handle without
                    // fighting the drag — the same arrangement the preview panel's scrub uses.
                    Binding on value {
                        when: !scrubSlider.pressed
                        value: root.currentSeconds
                    }
                }
            }

            // Staged program as one lane, so the punches are visible without going back to the
            // main timeline — which still shows the uncut stack until Save.
            Item {
                id: laneStrip
                width: parent.width
                height: 22

                readonly property list<multicamProgramClip> programClips: EditorState.multicamProgramClips
                readonly property real span: Math.max(0.001, root.durationSeconds)

                MulticamLaneTrack { }

                Repeater {
                    model: laneStrip.programClips

                    MulticamProgramSegment {
                        laneWidth: laneStrip.width
                        laneHeight: laneStrip.height
                        span: laneStrip.span
                    }
                }

                // Playhead.
                MulticamLanePlayhead {
                    fraction: root.currentSeconds / laneStrip.span
                }
            }
        }

        Item {
            id: footer
            width: parent.width
            height: Theme.controlHeight

            ThemedButton {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Cancel")
                variant: "ghost"
                onClicked: root.close()
            }

            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.spacingSm

                ThemedButton {
                    text: qsTr("Save as separate tracks")
                    variant: "secondary"
                    enabled: root.angles.length > 0
                    onClicked: root.commitAndClose(function () {
                        EditorState.saveMulticamAsSeparateTracks()
                    })
                }

                ThemedButton {
                    text: qsTr("Save combined")
                    variant: "primary"
                    enabled: root.angles.length > 0
                    onClicked: root.commitAndClose(function () {
                        EditorState.saveMulticamCombined()
                    })
                }
            }
        }
    }
}
