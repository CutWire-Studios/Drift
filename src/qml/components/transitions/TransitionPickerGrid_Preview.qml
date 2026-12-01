import QtQuick
import Drift

Item {
    implicitHeight: 560

    Row {
        anchors.fill: parent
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
