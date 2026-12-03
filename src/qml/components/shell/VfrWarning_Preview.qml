import QtQuick
import Drift

Item {
    implicitWidth: 240
    implicitHeight: 80

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingXl

        VfrWarning { }
        VfrWarning { size: 24 }
        VfrWarning {
            size: 32
            background: Theme.c.vfrWarning.foreground
            foreground: Theme.c.vfrWarning.background
        }
    }
}
