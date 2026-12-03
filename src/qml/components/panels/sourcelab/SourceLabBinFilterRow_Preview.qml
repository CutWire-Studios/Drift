import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 120

    Column {
        anchors.fill: parent
        spacing: Theme.spacingMd

        SourceLabBinFilterRow {
            width: parent.width
            filter: "all"
        }

        SourceLabBinFilterRow {
            width: parent.width
            filter: "video"
            kind: "video"
        }
    }
}
