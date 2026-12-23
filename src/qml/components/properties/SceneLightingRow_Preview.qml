import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 80

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        model3d: true
    }

    SceneLightingRow {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingMd
    }
}
