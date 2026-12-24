import QtQuick
import Drift

Item {
    implicitWidth: 380
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    Component.onCompleted: Theme.inputModeOverride = "touch"
    Component.onDestruction: Theme.inputModeOverride = ""

    PreviewMockData {
        id: mock
        procedural: true
    }

    AndroidSceneLightsPage {
        anchors.fill: parent
    }
}
