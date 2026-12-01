import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 640

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    AudioSheetPanel {
        anchors.fill: parent
    }
}
