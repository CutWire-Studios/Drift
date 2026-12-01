import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 480

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    ProceduralEditorPanel {
        anchors.fill: parent
        shown: true
    }
}
