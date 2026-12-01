import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 520

    TransitionPickerPopup {
        id: popup
    }

    Component.onCompleted: popup.openFor(-1, -1, "", "", null, 20, 20)
}
