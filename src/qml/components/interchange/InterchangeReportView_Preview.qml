import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 480

    Column {
        anchors.fill: parent
        spacing: Theme.spacingMd

        InterchangeReportView {
            width: parent.width
            height: 340
            report: ({ "issues": [
                { "severity": "error", "category": "media", "message": "Source file is missing", "itemName": "clip-01.mov", "at": 2.0, "count": 1, "detail": "/footage/clip-01.mov" },
                { "severity": "dropped", "category": "effect", "message": "Effect is not supported", "itemName": "Glow", "at": 5.5, "count": 3, "detail": "" },
                { "severity": "degraded", "category": "transition", "message": "Transition replaced by a dissolve", "itemName": "Wipe", "at": 8.0, "count": 1, "detail": "" },
                { "severity": "info", "category": "timing", "message": "Frame rate converted", "itemName": "", "at": -1, "count": 1, "detail": "" }
            ] })
        }

        InterchangeReportView {
            width: parent.width
            height: 100
            report: ({ "issues": [] })
        }
    }
}
