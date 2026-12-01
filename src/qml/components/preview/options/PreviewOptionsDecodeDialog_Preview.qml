import QtQuick
import Drift

Item {
    implicitWidth: 720
    implicitHeight: 420

    PreviewOptionsDecodeDialog {
        id: dlg
    }

    Component.onCompleted: dlg.confirm({ id: "vaapi", warn: true,
                                         note: "This decoder runs on a different graphics card than the preview, so every frame is copied between them." })
}
