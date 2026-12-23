import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 320
    implicitHeight: 300

    // The sliders ease to their values after they are made.
    property bool previewReady: false
    Timer {
        interval: 600
        running: mock.ready
        onTriggered: parent.previewReady = true
    }

    PreviewMockData {
        id: mock
        sceneGraph: true
    }

    Component.onCompleted: SceneGraph.watch(root)

    // A number, a vector with the link toggle, and a wired input.
    Column {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        spacing: Theme.spacingLg

        Repeater {
            model: mock.ready ? [["ball", "radius"], ["spin", "scale"], ["spin", "geometry"],
                                 ["paint", "baseColor"]] : []

            SceneInputRow {
                required property var modelData
                width: parent.width
                controller: SceneGraph
                nodeId: modelData[0]
                input: SceneGraph.nodeInfo(modelData[0]).inputs.find(i => i.id === modelData[1])
            }
        }
    }
}
