import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 140

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        MediaAssetsViewToolbar {
            gridMode: true
            viewMode: "grid"
        }
        MediaAssetsViewToolbar {
            viewMode: "list"
            sortByKind: true
        }
        MediaAssetsViewToolbar {
            viewMode: "tree"
            treeMode: true
        }
    }
}
