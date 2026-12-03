import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 720

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        vector: true
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inspector.height
        clip: true

        VectorInspector {
            id: inspector
            width: parent.width
        }
    }
}
