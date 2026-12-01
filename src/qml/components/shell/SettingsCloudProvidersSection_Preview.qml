import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 480

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        contentWidth: width
        contentHeight: section.height
        clip: true

        SettingsCloudProvidersSection {
            id: section
        }
    }
}
