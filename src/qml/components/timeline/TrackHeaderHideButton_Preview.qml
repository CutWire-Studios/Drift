import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    Item {
        width: 24
        height: 24
        TrackHeaderHideButton {
            shown: true
            hideLabel: "Hide track"
        }
    }
    Item {
        width: 24
        height: 24
        TrackHeaderHideButton {
            shown: true
            trackHidden: true
            hideLabel: "Show track"
        }
    }
}
