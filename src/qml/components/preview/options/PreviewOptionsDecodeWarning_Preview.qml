import QtQuick
import Drift

Item {
    implicitWidth: 200
    implicitHeight: 60

    Row {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        PreviewOptionsDecodeWarning {
            mode: ({ warn: true, note: "Decodes on a different graphics card." })
        }
        PreviewOptionsDecodeWarning {
            mode: ({ warn: false, note: "" })
        }
    }
}
