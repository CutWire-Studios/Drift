import QtQuick
import Drift

Item {
    implicitWidth: 340
    implicitHeight: 320

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    SourceLabEnhanceSection {
        anchors.left: parent.left
        anchors.right: parent.right
    }
}
