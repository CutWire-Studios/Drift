import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 160

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        MediaAssetsFormatRow {
            columnWidth: 380
            modelData: ({ glyph: Theme.icons.video, label: "Video", formats: "MP4 · MOV · MKV · WebM" })
        }
        MediaAssetsFormatRow {
            columnWidth: 380
            modelData: ({ glyph: Theme.icons.box, label: "3D", formats: "glTF binary (.glb) · Gaussian splats (.sog, .ply, .zip)" })
        }
    }
}
