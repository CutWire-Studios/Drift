import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 160

    Column {
        anchors.centerIn: parent
        spacing: Theme.spacingMd

        AssetsPanelImportSplit { }
        AssetsPanelImportSplit { compact: true }
        AssetsPanelImportSplit { showCollect: false }
        AssetsPanelImportSplit { importing: true }
    }
}
