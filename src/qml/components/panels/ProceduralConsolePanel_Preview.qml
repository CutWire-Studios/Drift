import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 320

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        procedural: true
    }

    ProceduralConsolePanel {
        anchors.fill: parent
        shown: true
    }
}
