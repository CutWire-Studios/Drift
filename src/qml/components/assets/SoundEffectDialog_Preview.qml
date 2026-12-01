import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 480

    SoundEffectDialog {
        id: dlg
    }

    Component.onCompleted: dlg.open()
}
