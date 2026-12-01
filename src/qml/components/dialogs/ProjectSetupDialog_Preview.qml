import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    ProjectSetupDialog {
        id: dlg
        sourceName: "sunset-waves.mp4"
        outWidth: 1080
        outHeight: 1920
        aspectMode: "9:16"
    }
}
