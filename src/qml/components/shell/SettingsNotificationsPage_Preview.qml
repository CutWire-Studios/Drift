import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 720

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.spacing3xl
        contentWidth: width
        contentHeight: page.height
        clip: true

        SettingsNotificationsPage {
            id: page
        }
    }
}
