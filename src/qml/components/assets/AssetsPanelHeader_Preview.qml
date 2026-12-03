import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 200

    Column {
        anchors.fill: parent
        spacing: Theme.spacingMd

        AssetsPanelHeader {
            width: parent.width
            height: Theme.panelHeaderHeight
            title: "Media"
            showActions: true
        }
        AssetsPanelHeader {
            width: parent.width
            height: Theme.panelHeaderHeight
            title: "Media"
            showActions: true
            importing: true
        }
        AssetsPanelHeader {
            width: 240
            height: Theme.panelHeaderHeight
            title: "Media"
            showActions: true
        }
        AssetsPanelHeader {
            width: parent.width
            height: Theme.panelHeaderHeight
            title: "Text"
        }
    }
}
