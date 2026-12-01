import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 200

    Column {
        width: parent.width
        spacing: Theme.spacingMd

        SubtitleCueGridToolbar {
            width: parent.width
            cueCount: 24
            selectedCount: 3
            canInsertAfter: true
            canDelete: true
            timelineTimes: true
        }
        SubtitleCueGridToolbar {
            width: parent.width
            follow: false
            cueCount: 0
        }
    }
}
