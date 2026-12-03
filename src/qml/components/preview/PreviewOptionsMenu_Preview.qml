import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 360

    readonly property var toolWindow: menu

    PreviewOptionsMenu {
        id: menu
        x: 40
        y: 20
    }

    Component.onCompleted: menu.open()
}
