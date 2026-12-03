import QtQuick
import Drift

Item {
    implicitWidth: 720
    implicitHeight: 560

    readonly property var toolWindow: dlg

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready)
                dlg.openFor(0, 0)
        }
    }

    TimelineReplaceClipDialog {
        id: dlg
    }
}
