import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 460

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacing3xl

        AgentAccessControls {
            width: 420
        }

        AgentAccessControls {
            width: 420
            showIntro: false
            detailsOpen: true
        }
    }
}
