import QtQuick
import Drift

Item {
    implicitWidth: 300
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        procedural: true
        model3d: true
        camera: true
        light: true
    }

    Outliner3dPanel {
        anchors.fill: parent
        shown: true
    }
}
