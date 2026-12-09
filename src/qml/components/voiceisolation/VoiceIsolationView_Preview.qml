import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 480

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    VoiceIsolationView {
        anchors.fill: parent
    }
}
