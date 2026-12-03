import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 260

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingXs

        ScenesShotRow {
            width: parent.width
            modelData: ({ index: 0, thumbnailSeconds: 1.5, sourceStart: 0, sourceEnd: 4.2, duration: 4.2,
                          labels: ["beach", "waves", "sunset"], motion: 0.6, loudness: 0.3 })
        }
        ScenesShotRow {
            width: parent.width
            modelData: ({ index: 1, thumbnailSeconds: 6, sourceStart: 4.2, sourceEnd: 10, duration: 5.8,
                          labels: [], motion: 0.1, loudness: 0.9 })
        }
    }
}
