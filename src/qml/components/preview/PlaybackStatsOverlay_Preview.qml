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

    onPreviewReadyChanged: if (previewReady) EditorState.playing = true
}
