import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 240

    Rectangle {
        anchors.fill: parent
        color: Theme.c.panelFrame.background

        AssetsPanelImportOverlay {
            active: true
        }
    }
}
