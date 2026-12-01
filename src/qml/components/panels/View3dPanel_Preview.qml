import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 520

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    View3dPanel {
        anchors.fill: parent
        shown: true
    }
}
