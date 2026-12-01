import QtQuick
import Drift

Item {
    implicitWidth: 600
    implicitHeight: content.implicitHeight

    Column {
        id: content
        width: parent.width
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        ClipFilmstrip {
            width: 560
            height: 68
            sourcePath: PreviewMediaDir + "/sunset-waves.mp4"
            sourceDuration: 10
            inPoint: 0
            outPoint: 10
            viewW: 560
        }
        ClipFilmstrip {
            width: 280
            height: 68
            sourcePath: PreviewMediaDir + "/sunset-waves.mp4"
            sourceDuration: 10
            inPoint: 2
            outPoint: 6
            viewW: 280
        }
    }
}
