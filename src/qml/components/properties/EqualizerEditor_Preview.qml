import QtQuick
import Drift

// The equalizer at the width of the desktop inspector and, below it, of a narrow phone one.
Rectangle {
    implicitWidth: 420
    implicitHeight: 760
    color: Theme.c.panelFrame.background

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (!mock.ready)
                return
            const track = EditorState.selectedTrack
            const clip = EditorState.selectedClip
            EditorState.addAudioEffect(track, clip, "utility.eq")
            EditorState.setAudioEffectParam(track, clip, 0, "lowcut_freq", 80)
            EditorState.setAudioEffectParam(track, clip, 0, "low", 4)
            EditorState.setAudioEffectParam(track, clip, 0, "lowmid", -7)
            EditorState.setAudioEffectParam(track, clip, 0, "highmid", 5)
            EditorState.setAudioEffectParam(track, clip, 0, "high", 9)
        }
    }

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingLg
        spacing: Theme.spacingXl

        Repeater {
            model: [parent.width, 270]

            delegate: EqualizerEditor {
                required property real modelData
                width: modelData
                track: EditorState.selectedTrack
                clip: EditorState.selectedClip
                effectIndex: 0
            }
        }
    }
}
