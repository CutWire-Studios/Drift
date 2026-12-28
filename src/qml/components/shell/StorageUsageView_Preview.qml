import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 760

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.spacing3xl
        contentWidth: width
        contentHeight: view.height
        clip: true

        StorageUsageView {
            id: view
            width: parent.width
        }
    }
}
