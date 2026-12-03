import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 220

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    KeyframeGraph {
        width: parent.width
        pxPerSecond: 60
        contentWidth: 960
        keyframesTab: true
    }
}
