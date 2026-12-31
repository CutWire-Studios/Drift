import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 720

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    // Puts the first installed audio effect that has presets on the selected clip, so the chip
    // row, the "More" fold and the chain row have something to show.
    Connections {
        target: mock
        function onReadyChanged() {
            if (!mock.ready)
                return
            const catalog = EditorState.audioEffectCatalog()
            for (let i = 0; i < catalog.length; ++i) {
                if (catalog[i].presets.length > 0) {
                    EditorState.addAudioEffect(EditorState.selectedTrack, EditorState.selectedClip, catalog[i].id)
                    return
                }
            }
            if (catalog.length > 0)
                EditorState.addAudioEffect(EditorState.selectedTrack, EditorState.selectedClip, catalog[0].id)
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inspector.height
        clip: true

        AudioEffectsInspector {
            id: inspector
            width: parent.width
        }
    }
}
