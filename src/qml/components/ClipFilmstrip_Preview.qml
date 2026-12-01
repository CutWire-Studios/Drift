import QtQuick
import Drift

Item {
    id: root

    implicitWidth: 600
    implicitHeight: content.implicitHeight

    property string strip: ""
    readonly property bool previewReady: mock.ready && root.strip.length > 0

    // The strip is generated when the media is imported, so it is known once placement is done.
    PreviewMockData {
        id: mock

        onReadyChanged: if (ready)
            root.strip = AssetLibrary.filmstripAt(AssetLibrary.indexOfId(
                AssetLibrary.assetIdForPath(PreviewMediaDir + "/sunset-waves.mp4")))
    }

    Column {
        id: content
        width: parent.width
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        ClipFilmstrip {
            width: 560
            height: 68
            filmstripPath: root.strip
            sourcePath: PreviewMediaDir + "/sunset-waves.mp4"
            sourceDuration: 10
            inPoint: 0
            outPoint: 10
            viewW: 560
        }
        ClipFilmstrip {
            width: 280
            height: 68
            filmstripPath: root.strip
            sourcePath: PreviewMediaDir + "/sunset-waves.mp4"
            sourceDuration: 10
            inPoint: 2
            outPoint: 6
            viewW: 280
        }
    }
}
