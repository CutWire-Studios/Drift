import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 200

    ExtrasStore {
        id: mockStore

        visible: false
        selection: ({ "sample.addon": true })
    }

    ExtrasInstallBar {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        store: mockStore
    }
}
