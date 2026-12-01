import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 520

    readonly property var toolWindow: popup

    Component.onCompleted: {
        Toasts.info("Project saved.")
        Toasts.success("Export finished: summer-trip.mp4")
        Toasts.warning("Proxy is out of date for 2 clips.")
        Toasts.post("error", "Could not read /home/user/Videos/missing.mp4", 0, "Locate", () => {})
    }

    NotificationsPopup {
        id: popup
        x: Theme.spacingXl
        y: Theme.spacingXl
    }
}
