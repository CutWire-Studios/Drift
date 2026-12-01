import QtQuick
import Drift

Item {
    id: root

    implicitWidth: 360
    implicitHeight: 420

    property bool effectAdded: false
    readonly property bool previewReady: mock.ready && root.effectAdded

    PreviewMockData {
        id: mock

        // The section only shows while the selected clip carries an effect that needs it.
        onReadyChanged: if (ready) {
            EditorState.addEffect(EditorState.selectedTrack, EditorState.selectedClip, "stylize.outline")
            root.effectAdded = true
        }
    }

    EffectsMaskSection {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
    }
}
