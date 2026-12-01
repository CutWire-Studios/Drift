import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 160

    // The real store prunes selections that are not in the catalogue, and the catalogue is empty
    // offline, so the bar is fed plain selection state here. Queue mode needs real downloads.
    component FakeStore: QtObject {
        property var selectedIds: []
        readonly property bool selecting: selectedIds.length > 0
        readonly property bool detailOpen: false
        property var transfers: ({})
        function clearSelection() {
        }
    }

    FakeStore {
        id: one
        selectedIds: ["preview.one"]
    }

    FakeStore {
        id: several
        selectedIds: ["preview.one", "preview.two", "preview.three"]
    }

    Column {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        spacing: Theme.spacingLg

        ExtrasInstallBar {
            width: parent.width
            store: one
        }
        ExtrasInstallBar {
            width: parent.width
            store: several
        }
    }
}
