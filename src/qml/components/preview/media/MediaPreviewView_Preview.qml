import QtQuick
import Drift

Item {
    implicitWidth: 1000
    implicitHeight: 640

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    onPreviewReadyChanged: if (previewReady)
        view.openFor(AssetLibrary.indexOfId(AssetLibrary.assetIdForPath(PreviewMediaDir + "/sunset-waves.mp4")))

    MediaPreviewView {
        id: view
        anchors.fill: parent
        shortcutsEnabled: false
    }
}
