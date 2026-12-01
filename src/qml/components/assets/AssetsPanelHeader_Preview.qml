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
            title: "Media"
            showActions: true
        }
        AssetsPanelHeader {
            width: parent.width
            title: "Media"
            showActions: true
            importing: true
        }
        AssetsPanelHeader {
            width: 240
            title: "Media"
            showActions: true
        }
        AssetsPanelHeader {
            width: parent.width
            title: "Text"
        }
    }
}
