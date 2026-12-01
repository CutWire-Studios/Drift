import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 420

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Viewport3dPanel {
        anchors.fill: parent
        shown: true
    }
}
