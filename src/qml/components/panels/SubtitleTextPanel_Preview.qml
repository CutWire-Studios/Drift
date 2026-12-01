import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 480

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        subtitles: true
    }

    SubtitleTextPanel {
        anchors.fill: parent
        shown: true
    }
}
