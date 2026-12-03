import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    ImageSequenceDialog {
        id: dlg
        found: [
            { displayName: "frame_####.png", frameCount: 240, skippedAfterGap: 0 },
            { displayName: "render_####.exr", frameCount: 96, skippedAfterGap: 12 }
        ]
    }
}
