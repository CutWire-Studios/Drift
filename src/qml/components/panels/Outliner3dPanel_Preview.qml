import QtQuick
import Drift

Item {
    implicitWidth: 300
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Outliner3dPanel {
        anchors.fill: parent
        shown: true
    }
}
