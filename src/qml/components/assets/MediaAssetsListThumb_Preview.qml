import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 80

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingMd

        MediaAssetsListThumb {
            folder: true
        }
        MediaAssetsListThumb {
            kind: "video"
            liveThumbnailPath: PreviewMediaDir + "/sunset-waves.mp4"
        }
        MediaAssetsListThumb {
            kind: "video"
            showVfr: true
        }
        MediaAssetsListThumb {
            kind: "video"
            showMissing: true
        }
    }
}
