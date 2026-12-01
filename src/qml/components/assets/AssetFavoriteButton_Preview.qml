import QtQuick
import Drift

Item {
    implicitWidth: 160
    implicitHeight: 60

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingLg

        AssetFavoriteButton {
            tabId: "effects"
            itemId: "preview-a"
        }
        AssetFavoriteButton {
            tabId: "effects"
            itemId: "preview-b"
            enabled: false
        }
    }
}
