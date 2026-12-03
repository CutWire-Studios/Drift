import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 320

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
        procedural: true
    }

    ProceduralParamsPanel {
        anchors.fill: parent
        shown: true
    }
}
