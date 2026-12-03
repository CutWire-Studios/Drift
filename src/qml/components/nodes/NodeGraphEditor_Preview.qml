import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 560

    NodeGraphEditor {
        anchors.fill: parent
        controller: Forge
    }
}
