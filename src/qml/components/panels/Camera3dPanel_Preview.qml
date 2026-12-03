import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        camera: true
    }

    Camera3dPanel {
        anchors.fill: parent
        shown: true
    }
}
