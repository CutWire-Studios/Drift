import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 120

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        subtitles: true
    }

    SubtitleCueLane {
        width: parent.width
        pxPerSecond: 60
        contentWidth: 960
    }
}
