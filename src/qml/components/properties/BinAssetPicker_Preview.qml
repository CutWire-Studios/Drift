import QtQuick
import QtQuick.Controls.Basic
import Drift

Item {
    id: root
    implicitWidth: 480
    implicitHeight: 420

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    BinAssetPicker {
        id: picker
        parent: root
        anchors.centerIn: root
        modal: false
        closePolicy: Popup.NoAutoClose
        currentAssetId: AssetLibrary.count > 0 ? AssetLibrary.assetIdAt(0) : ""
    }

    Component.onCompleted: picker.open()
}
