import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    PreviewViewport {
        anchors.fill: parent
        anchors.margins: Theme.spacingLg
    }
}
