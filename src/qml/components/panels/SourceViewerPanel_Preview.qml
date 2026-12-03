import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready)
                panel.openAsset(AssetLibrary.indexOfId(AssetLibrary.assetIdForPath(PreviewMediaDir + "/sunset-waves.mp4")))
        }
    }

    SourceViewerPanel {
        id: panel
        anchors.fill: parent
        shown: true
    }
}
