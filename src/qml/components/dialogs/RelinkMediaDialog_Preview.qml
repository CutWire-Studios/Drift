import QtQuick
import Drift

Item {
    implicitWidth: 840
    implicitHeight: 560

    readonly property var toolWindow: dlg

    ListModel {
        id: sampleRows
        dynamicRoles: true

        readonly property int resolvedCount: 1

        Component.onCompleted: {
            append({
                asset: "a1",
                name: "Shot_001.mov",
                oldPath: "D:/Footage/Reel1/Shot_001.mov",
                clips: 3,
                newPath: "/media/Footage/Reel1/Shot_001.mov",
                candidates: [],
                reason: ""
            })
            append({
                asset: "a2",
                name: "Take_04.mp4",
                oldPath: "D:/Footage/Reel1/Take_04.mp4",
                clips: 1,
                newPath: "",
                candidates: [
                    "/media/Day1/Take_04.mp4",
                    "/media/Day2/Take_04.mp4"
                ],
                reason: "several files of that name fit"
            })
            append({
                asset: "a3",
                name: "Title_Overlay.avi",
                oldPath: "D:/Overlays/Title_Overlay.avi",
                clips: 1,
                newPath: "",
                candidates: [],
                reason: "no file of that name"
            })
        }
    }

    RelinkMediaDialog {
        id: dlg
        previewModel: sampleRows
    }
}
