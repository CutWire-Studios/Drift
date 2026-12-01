import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 230

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        Item {
            width: parent.width
            height: 40

            MediaAssetsListLabels {
                width: parent.width
                assetName: "sunset-waves.mp4"
                kind: "video"
                duration: "0:10"
            }
        }
        Item {
            width: parent.width
            height: 40

            MediaAssetsListLabels {
                width: parent.width
                assetName: "interview-take-3.mov"
                kind: "video"
                duration: "2:31"
                proxyState: "ready"
                editFriendly: true
            }
        }
        Item {
            width: parent.width
            height: 40

            MediaAssetsListLabels {
                width: parent.width
                assetName: "B-roll"
                folder: true
            }
        }
    }
}
