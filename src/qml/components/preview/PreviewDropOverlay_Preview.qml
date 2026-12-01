import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 220

    Row {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        Rectangle {
            width: 340
            height: 191
            color: Theme.c.previewViewport.background

            PreviewDropOverlay {
                anchors.fill: parent
                hoveringExternalFiles: true
            }
        }

        Rectangle {
            width: 340
            height: 191
            color: Theme.c.previewViewport.background

            PreviewDropOverlay {
                anchors.fill: parent
                plan: ({ accepted: true, mode: "clip", x: 600, y: 300, width: 700, height: 400, rotation: 8 })
            }
        }
    }
}
