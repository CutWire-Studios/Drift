import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 480

    readonly property var toolWindow: dlg

    SoundEffectDialog {
        id: dlg
    }

    Component.onCompleted: dlg.open()
}
