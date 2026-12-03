import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    ThemeTrustDialog {
        id: dlg
        themeId: "midnight"
        slots: ["Button.qml", "Slider.qml", "ComboBox.qml"]
    }
}
