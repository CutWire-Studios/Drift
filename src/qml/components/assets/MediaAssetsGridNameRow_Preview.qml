import QtQuick
import Drift

Item {
    implicitWidth: 260
    implicitHeight: 140

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        MediaAssetsGridNameRow {
            assetName: "sunset-waves.mp4"
        }
        MediaAssetsGridNameRow {
            assetName: "interview-take-3.mov"
            proxyState: "ready"
            editFriendly: true
        }
        MediaAssetsGridNameRow {
            assetName: "mask.png"
            proxyState: "building"
            maskRole: "matte"
        }
    }
}
