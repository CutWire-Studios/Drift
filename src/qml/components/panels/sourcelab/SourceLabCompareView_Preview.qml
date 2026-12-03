import QtQuick
import Drift

Item {
    implicitWidth: 720
    implicitHeight: 420

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    SourceLabCompareView {
        anchors.fill: parent
        mode: "split"
        tool: "crop"
        assetId: EditorState.sourceLab.currentAssetId
    }
}
