import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 720

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inspector.height
        clip: true

        AudioEffectsInspector {
            id: inspector
            width: parent.width
        }
    }
}
