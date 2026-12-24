import QtQuick
import Drift

Item {
    implicitWidth: 380
    implicitHeight: 760

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        environment: true
    }

    AndroidEnvironmentPage {
        anchors.fill: parent
    }
}
