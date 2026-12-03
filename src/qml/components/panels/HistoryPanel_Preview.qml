import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 480

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    HistoryPanel {
        anchors.fill: parent
    }
}
