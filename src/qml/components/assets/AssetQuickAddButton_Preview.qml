import QtQuick
import Drift

Item {
    implicitWidth: 240
    implicitHeight: 60

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingLg

        AssetQuickAddButton { }
        AssetQuickAddButton { revealed: true }
        AssetQuickAddButton {
            revealed: true
            done: true
        }
        AssetQuickAddButton {
            revealed: true
            enabled: false
        }
    }
}
