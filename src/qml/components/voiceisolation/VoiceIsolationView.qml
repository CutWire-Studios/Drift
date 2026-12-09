import QtQuick
import QtMultimedia
import Drift

// Audition surface for voice isolation. Loaded for one clip: a short window of it is run through the
// model, the original, voice, and backing track are compared side by side, and only then is the
// whole clip rendered. Hosted by VoiceIsolationWindow and by the Voice Isolation panel.
Item {
    id: root

    property int trackIndex: -1
    property int clipIndex: -1
    property real clipDurationSeconds: 0
    property bool showCancel: true

    // Rendered snippets for the three takes. Empty until the first preview lands.
    property string originalPath: ""
    property string vocalsPath: ""
    property string accompanimentPath: ""
    property string chosenTake: "original"

    readonly property real previewSpan: 8
    readonly property bool hasPreview: originalPath !== "" && vocalsPath !== "" && accompanimentPath !== ""
    readonly property bool busy: EditorState.voiceIsolation.running

    signal cancelRequested()
    signal applied()

    function openFor(track, clip, durationSeconds) {
        root.trackIndex = track
        root.clipIndex = clip
        root.clipDurationSeconds = durationSeconds
        root.originalPath = ""
        root.vocalsPath = ""
        root.accompanimentPath = ""
        root.chosenTake = "original"
        windowSlider.value = 0
        EditorState.voiceIsolation.preview(track, clip, 0)
    }

    function stopPlayback() {
        player.pause()
    }

    function release() {
        player.stop()
        if (EditorState.voiceIsolation.running)
            EditorState.voiceIsolation.cancel()
    }

    Connections {
        target: EditorState.voiceIsolation
        function onPreviewReady(originalPath, vocalsPath, accompanimentPath) {
            player.stop()
            root.originalPath = originalPath
            root.vocalsPath = vocalsPath
            root.accompanimentPath = accompanimentPath
        }
        function onFinished(ok, message) {
            if (ok)
                root.applied()
        }
    }

    MediaPlayer {
        id: player
        audioOutput: AudioOutput {}
        // A bare absolute path in a url property would be resolved against this file's directory;
        // the snippets live in the app data cache, so they have to be spelled out as file: URLs.
        source: root.hasPreview
                ? Qt.resolvedUrl("file://" + (root.chosenTake === "original" ? root.originalPath
                                             : root.chosenTake === "vocals" ? root.vocalsPath
                                             : root.accompanimentPath))
                : ""
    }

    // Switching takes mid-audition should land on the same moment in the other take, otherwise the
    // comparison is worthless.
    onChosenTakeChanged: {
        if (!root.hasPreview)
            return
        const wasPlaying = player.playbackState === MediaPlayer.PlayingState
        const at = player.position
        player.stop()
        player.position = at
        if (wasPlaying)
            player.play()
    }

    Flickable {
        id: scroller
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: footer.top
        clip: true
        contentWidth: width
        contentHeight: content.height + Theme.spacingLg * 2
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: content
            x: Theme.spacingLg
            y: Theme.spacingLg
            width: scroller.width - Theme.spacingLg * 2
            spacing: Theme.spacingLg

            ThemedLabel {
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("A short section of the clip is previewed here. Confirming runs the whole clip and adds the result as a new audio track above this one — the original is left untouched.")
            }

            Column {
                width: parent.width
                spacing: Theme.spacingMd

                Repeater {
                    model: [
                        { label: qsTr("Original"), take: "original", path: root.originalPath },
                        { label: qsTr("Voice only"), take: "vocals", path: root.vocalsPath },
                        { label: qsTr("Backing track only"), take: "accompaniment", path: root.accompanimentPath }
                    ]

                    delegate: DenoiseWaveformLane {
                        width: content.width
                        selected: root.chosenTake === modelData.take
                        hasPreview: root.hasPreview
                        sourcePlayer: player
                        onPicked: root.chosenTake = modelData.take
                    }
                }
            }

            Flow {
                width: parent.width
                spacing: Theme.spacingMd

                ThemedButton {
                    variant: "secondary"
                    text: player.playbackState === MediaPlayer.PlayingState ? qsTr("Stop") : qsTr("Play")
                    enabled: root.hasPreview
                    onClicked: player.playbackState === MediaPlayer.PlayingState
                               ? player.stop() : player.play()
                }

                ThemedToggleButton {
                    text: qsTr("Original")
                    checked: root.chosenTake === "original"
                    enabled: root.hasPreview
                    onClicked: root.chosenTake = "original"
                }

                ThemedToggleButton {
                    text: qsTr("Voice only")
                    checked: root.chosenTake === "vocals"
                    enabled: root.hasPreview
                    onClicked: root.chosenTake = "vocals"
                }

                ThemedToggleButton {
                    text: qsTr("Backing track only")
                    checked: root.chosenTake === "accompaniment"
                    enabled: root.hasPreview
                    onClicked: root.chosenTake = "accompaniment"
                }
            }

            Column {
                width: parent.width
                spacing: Theme.spacingSm
                visible: root.clipDurationSeconds > root.previewSpan

                Item {
                    width: parent.width
                    height: fromLabel.height

                    ThemedLabel {
                        id: fromLabel
                        text: qsTr("Preview from")
                    }

                    ThemedLabel {
                        anchors.right: parent.right
                        text: windowSlider.value.toFixed(1) + qsTr("s")
                    }
                }

                ThemedSlider {
                    id: windowSlider
                    label: qsTr("Preview from")
                    width: parent.width
                    from: 0
                    to: Math.max(0.001, root.clipDurationSeconds - root.previewSpan)
                    enabled: !EditorState.voiceIsolation.running
                    // Re-rendering on every tick would queue a model run per pixel of drag.
                    onPressedChanged: {
                        if (!pressed)
                            EditorState.voiceIsolation.preview(root.trackIndex, root.clipIndex, value)
                    }
                }
            }

            Column {
                width: parent.width
                spacing: Theme.spacingSm
                visible: EditorState.voiceIsolation.running

                LabelledProgressRing {
                    anchors.horizontalCenter: parent.horizontalCenter
                    ringSize: 64
                    value: EditorState.voiceIsolation.progress
                    indeterminate: EditorState.voiceIsolation.progress <= 0
                }

                ThemedLabel {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: EditorState.voiceIsolation.status
                }

                ThemedButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    variant: "destructive"
                    text: qsTr("Cancel")
                    onClicked: EditorState.voiceIsolation.cancel()
                }
            }
        }
    }

    Row {
        id: footer
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.spacingLg
        spacing: Theme.spacingMd

        ThemedButton {
            visible: root.showCancel
            variant: "ghost"
            text: qsTr("Cancel")
            onClicked: root.cancelRequested()
        }

        ThemedButton {
            variant: "secondary"
            text: qsTr("Remove vocals")
            enabled: root.hasPreview && !EditorState.voiceIsolation.running
            onClicked: {
                player.stop()
                EditorState.voiceIsolation.apply(root.trackIndex, root.clipIndex, "accompaniment")
            }
        }

        ThemedButton {
            variant: "primary"
            text: qsTr("Keep voice only")
            enabled: root.hasPreview && !EditorState.voiceIsolation.running
            onClicked: {
                player.stop()
                EditorState.voiceIsolation.apply(root.trackIndex, root.clipIndex, "vocals")
            }
        }
    }
}
