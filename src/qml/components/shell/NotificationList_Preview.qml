import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 420

    Component.onCompleted: {
        Toasts.info("Project saved.")
        Toasts.success("Export finished: summer-trip.mp4")
        Toasts.warning("Proxy is out of date for 2 clips.")
        Toasts.post("error", "Could not read /home/user/Videos/missing.mp4", 0, "Locate", () => {})
    }

    NotificationList {
        x: Theme.spacingXl
        y: Theme.spacingXl
        width: 340
        height: parent.height - Theme.spacingXl * 2
    }

    NotificationList {
        x: 380 + Theme.spacingXl
        y: Theme.spacingXl
        width: 340
        height: 160
        showTitle: false
    }
}
