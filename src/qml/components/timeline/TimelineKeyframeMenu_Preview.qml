import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready)
                menu.openFor(0, 1)
        }
    }

    TimelineKeyframeMenu {
        id: menu
        trackIndex: 0
        x: 16
        y: 16
    }
}
