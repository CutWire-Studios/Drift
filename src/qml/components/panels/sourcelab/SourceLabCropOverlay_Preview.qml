import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 300

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.c.sourceLabPanel.cardBackground

        SourceLabCropOverlay {
            anchors.fill: parent
            paintedWidth: parent.width
            paintedHeight: parent.height
        }
    }
}
