import QtQuick
import Drift

Item {
    implicitWidth: 860
    implicitHeight: 460

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Row {
        anchors.fill: parent
        spacing: 20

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
}
