import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    SourceViewerPanel {
        anchors.fill: parent
        shown: true
    }
}
