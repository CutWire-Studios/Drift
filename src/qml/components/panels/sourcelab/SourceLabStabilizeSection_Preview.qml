import QtQuick
import Drift

Item {
    implicitWidth: 340
    implicitHeight: 320

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    SourceLabStabilizeSection {
        anchors.left: parent.left
        anchors.right: parent.right
    }
}
