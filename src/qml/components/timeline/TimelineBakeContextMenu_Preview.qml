import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 240

    TimelineBakeContextMenu {
        id: menu
        bakeId: "sample"
        bakeState: "ready"
        Component.onCompleted: menu.popup(16, 16)
    }
}
