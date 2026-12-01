import QtQuick
import Drift

Row {
    implicitHeight: 560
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
