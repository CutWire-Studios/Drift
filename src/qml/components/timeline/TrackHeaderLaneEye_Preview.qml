import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    QtObject {
        id: stubColumn
        property var tracks: [{ "hidden": false }, { "hidden": true }]
    }

    TrackHeaderLaneEye {
        column: stubColumn
        modelData: 0
    }
    TrackHeaderLaneEye {
        column: stubColumn
        modelData: 1
    }
}
