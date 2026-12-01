import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    Item {
        width: 24
        height: 24
        TrackHeaderMicButton {
            shown: true
            trackIndex: 0
        }
    }
}
