import QtQuick
import Drift

Item {
    implicitWidth: 720
    implicitHeight: 420

    // PreviewHost opens it once the window exists; opening from Component.onCompleted is too early.
    readonly property var toolWindow: dlg

    PreviewOptionsDecodeDialog {
        id: dlg
        mode: ({ id: "vaapi", warn: true,
                 note: "This decoder runs on a different graphics card than the preview, so every frame is copied between them." })
    }
}
