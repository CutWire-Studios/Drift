import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 320

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    Rectangle {
        anchors.fill: parent
        color: Theme.c.previewViewport.background
    }

    PlaybackStatsOverlay {
        x: Theme.spacingLg
        y: Theme.spacingLg
    }

    // The overlay is hidden until the stats are switched on (Debug info, Playback tab).
    Component.onCompleted: EditorState.playback.stats.active = true

    onPreviewReadyChanged: if (previewReady) EditorState.playing = true
}
