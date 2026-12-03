import QtQuick
import Drift

Item {
    implicitWidth: 1000
    implicitHeight: 420

    Row {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        Rectangle {
            width: 480
            height: 380
            color: Theme.c.previewViewport.background

            Rectangle {
                x: 40
                y: 40
                width: 400
                height: 300
                color: Theme.c.previewViewport.border
            }

            CropFrame {
                anchors.fill: parent
                stageRect: Qt.rect(40, 40, 400, 300)
                spaceSize: Qt.size(1600, 1200)
                crop: Qt.rect(300, 200, 900, 700)
                showPresets: true
                touch: false
                onEdited: c => crop = c
            }
        }

        Rectangle {
            width: 480
            height: 380
            color: Theme.c.previewViewport.background

            Rectangle {
                x: 40
                y: 40
                width: 400
                height: 300
                color: Theme.c.previewViewport.border
            }

            CropFrame {
                anchors.fill: parent
                stageRect: Qt.rect(40, 40, 400, 300)
                spaceSize: Qt.size(1600, 1200)
                crop: Qt.rect(100, 100, 800, 450)
                aspect: 16 / 9
                editable: false
                touch: true
                showPresets: true
            }
        }
    }
}
