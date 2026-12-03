import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 560

    Component.onCompleted: {
        for (let row = 0; row < Forge.nodes.rowCount(); ++row) {
            const node = Forge.nodes.get(row)
            if (node.type === "tint") {
                Forge.select(node.nodeId, false)
                break
            }
        }
    }

    ForgeNodeTab {
        anchors.fill: parent
    }
}
