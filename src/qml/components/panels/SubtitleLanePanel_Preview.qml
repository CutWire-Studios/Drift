import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 320

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        subtitles: true
    }

    SubtitleLanePanel {
        anchors.fill: parent
        shown: true
    }
}
