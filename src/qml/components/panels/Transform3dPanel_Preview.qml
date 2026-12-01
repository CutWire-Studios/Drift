import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        model3d: true
    }

    Transform3dPanel {
        anchors.fill: parent
        shown: true
    }
}
