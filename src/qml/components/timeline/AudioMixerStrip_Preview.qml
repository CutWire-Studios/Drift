import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 460

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    AudioMixerStrip {
        width: parent.width
        height: parent.height
        resizing: true
        embedded: true
    }
}
