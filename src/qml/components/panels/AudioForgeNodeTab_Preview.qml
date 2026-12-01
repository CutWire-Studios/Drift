import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 560

    Component.onCompleted: {
        for (let row = 0; row < AudioForge.nodes.rowCount(); ++row) {
            const node = AudioForge.nodes.get(row)
            if (node.type === "filter") {
                AudioForge.select(node.nodeId, false)
                break
            }
        }
    }

    AudioForgeNodeTab {
        anchors.fill: parent
    }
}
