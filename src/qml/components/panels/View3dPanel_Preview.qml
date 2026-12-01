import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 520

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        model3d: true
    }

    View3dPanel {
        anchors.fill: parent
        shown: true
    }
}
