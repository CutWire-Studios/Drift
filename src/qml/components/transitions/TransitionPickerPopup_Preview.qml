import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 520

    // PreviewHost opens it once the window exists; openFor() from Component.onCompleted is too early.
    readonly property var toolWindow: popup

    TransitionPickerPopup {
        id: popup
        x: 20
        y: 20
    }
}
