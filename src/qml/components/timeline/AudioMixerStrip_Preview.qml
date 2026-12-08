import QtQuick
import Drift

Row {
    implicitWidth: 860
    implicitHeight: 460
    spacing: 20

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    AudioMixerStrip {
        width: 420
        height: parent.height
        resizing: true
        embedded: true
    }

    // A short timeline: the pan dial drops out so the meter and fader keep their room.
    AudioMixerStrip {
        width: 420
        height: 220
        resizing: true
        embedded: true
    }
}
