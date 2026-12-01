import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 120

    Column {
        width: parent.width
        spacing: Theme.spacingMd

        SubtitleLaneToolbar {
            width: parent.width
            cueCount: 24
            canDelete: true
        }
        SubtitleLaneToolbar {
            width: parent.width
            follow: false
        }
    }
}
