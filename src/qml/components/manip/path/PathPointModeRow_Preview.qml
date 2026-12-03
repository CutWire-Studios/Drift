import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    Row {
        anchors.fill: parent

        PreviewViewport {
            id: vp
            width: 640
            height: parent.height
            toolHost.forcedTool: "shapePath"
            toolHost.tools: ({ shapePath: tool })
        }

        Item {
            width: 300
            height: parent.height

            PathPointModeRow { }
        }
    }

    Component {
        id: tool
        PathEditor {
            canvas: vp.canvas
            backend: "draft"
        }
    }
}
