import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    Item {
        width: 24
        height: 24
        TrackHeaderMuteButton {
            shown: true
        }
    }
    Item {
        width: 24
        height: 24
        TrackHeaderMuteButton {
            shown: true
            trackMuted: true
        }
    }
}
