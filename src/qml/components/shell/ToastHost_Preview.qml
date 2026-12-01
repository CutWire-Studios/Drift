import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 220

    Component.onCompleted: {
        Toasts.post("error", "Export failed: the output folder is not writable.", 0, "Retry", () => {})
        Toasts.warning("Proxy is out of date.", 0)
        Toasts.info("Saved.", 0)
    }

    ToastHost {
        topMargin: 0
    }
}
