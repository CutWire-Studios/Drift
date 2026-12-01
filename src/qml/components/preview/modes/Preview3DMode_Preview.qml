import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock; model3d: true }

    PreviewViewport {
        id: vp
        anchors.fill: parent
        anchors.margins: Theme.spacingLg
        stream: 1

        Preview3DMode {
            anchors.fill: parent
            z: -1
            viewport: vp
        }
    }
}
