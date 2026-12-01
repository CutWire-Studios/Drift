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
        toolHost.forcedTool: "crop"
        toolHost.tools: ({ crop: tool })
    }

    Component {
        id: tool
        CropOverlay {
            previewViewport: vp
            previewCanvas: vp.canvas
        }
    }
}
