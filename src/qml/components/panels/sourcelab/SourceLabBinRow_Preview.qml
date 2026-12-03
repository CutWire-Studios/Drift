import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 200

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Column {
        anchors.fill: parent
        spacing: Theme.spacingXs

        SourceLabBinRow {
            width: parent.width
            asset: ({ "id": "a", "kind": "video", "name": "sunset-waves.mp4", "duration": "0:10", "width": 1920, "height": 1080, "fps": 29.97, "sampleRate": 48000, "thumbnailPath": "", "rating": 1, "rangeCount": 2 })
            current: true
        }

        SourceLabBinRow {
            width: parent.width
            asset: ({ "id": "b", "kind": "audio", "name": "music.mp3", "duration": "2:31", "width": 0, "height": 0, "fps": 0, "sampleRate": 44100, "thumbnailPath": "", "rating": 0, "rangeCount": 0 })
        }

        SourceLabBinRow {
            width: parent.width
            asset: ({ "id": "c", "kind": "image", "name": "poster.png", "duration": "", "width": 1200, "height": 800, "fps": 0, "sampleRate": 0, "thumbnailPath": "", "rating": -1, "rangeCount": 1 })
        }
    }
}
