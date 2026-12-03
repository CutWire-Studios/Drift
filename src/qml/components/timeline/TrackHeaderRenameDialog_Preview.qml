import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 280

    readonly property var toolWindow: dlg

    QtObject {
        id: stubColumn
        property int pendingRenameTrack: 0
    }

    TrackHeaderRenameDialog {
        id: dlg
        column: stubColumn
        Component.onCompleted: {
            dlg.nameField.text = "Video 1"
            dlg.open()
        }
    }
}
