import QtQuick
import Drift

Item {
    implicitWidth: 720
    implicitHeight: 160

    Column {
        anchors.fill: parent
        spacing: Theme.spacingLg

        PreviewTransportBar {
            width: parent.width
            projectFps: 30
            currentSeconds: 12.5
            durationSeconds: 60
            formatTimecode: s => "00:00:" + Math.floor(s) + ":00"
        }
        PreviewTransportBar {
            width: 360
            projectFps: 60
            currentSeconds: 3
            durationSeconds: 10
            fullscreen: true
            formatTimecode: s => "00:00:" + Math.floor(s) + ":00"
        }
    }
}
