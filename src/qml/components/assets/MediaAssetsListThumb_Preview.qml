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
            liveThumbnailPath: ":/app/drift.png"
        }
        MediaAssetsListThumb {
            kind: "video"
            showVfr: true
        }
        MediaAssetsListThumb {
            kind: "video"
            showMissing: true
        }
        MediaAssetsListThumb {
            kind: "video"
            showDamaged: true
            damageTip: "The file ends before its index was written."
        }
    }
}
