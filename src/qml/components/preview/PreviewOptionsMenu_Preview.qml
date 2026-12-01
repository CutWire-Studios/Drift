import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 360

    PreviewOptionsMenu {
        id: menu
        x: 40
        y: 20
    }

    Component.onCompleted: menu.open()
}
