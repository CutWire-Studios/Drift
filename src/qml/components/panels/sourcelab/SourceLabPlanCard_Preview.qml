import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 360

    Column {
        anchors.fill: parent
        spacing: Theme.spacingMd

        SourceLabPlanCard {
            width: parent.width
            plan: ({ "steps": ["Trim 0:01 to 0:04", "Copy video stream", "Copy audio stream"], "streamCopy": true, "encode": false, "outputDuration": 3.0 })
        }

        SourceLabPlanCard {
            width: parent.width
            plan: ({ "steps": ["Crop to 16:9", "Stabilize", "Encode H.264"], "streamCopy": false, "encode": true, "outputDuration": 8.5, "snappedIn": 1.0 })
        }

        SourceLabPlanCard {
            width: parent.width
            plan: ({ "steps": [], "error": "Nothing to do" })
        }
    }
}
