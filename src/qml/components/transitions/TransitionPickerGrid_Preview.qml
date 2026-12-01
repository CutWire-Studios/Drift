import QtQuick
import Drift

Item {
    implicitWidth: content.implicitWidth
    implicitHeight: 560

    Row {
        id: content
        height: parent.height
        padding: Theme.spacingMd
        spacing: Theme.spacingLg

        TransitionPickerGrid {
            width: 420
            height: 540
        }
        TransitionPickerGrid {
            width: 420
            height: 540
            trackIndex: 0
            currentKind: "crossfade"
            draggable: true
        }
    }
}
