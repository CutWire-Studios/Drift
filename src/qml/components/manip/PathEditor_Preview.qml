import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    PreviewViewport {
        id: vp
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        toolHost.forcedTool: "shapePath"
        toolHost.tools: ({ shapePath: tool })
    }

    Component {
        id: tool
        PathEditor {
            canvas: vp.canvas
            backend: "draft"
        }
    }
}
