import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 420

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Model3DLighting {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
    }
}
