import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 260

    Column {
        anchors.fill: parent
        spacing: Theme.spacingXs

        SourceLabRangeRow {
            width: parent.width
            entry: ({ "type": "range", "name": "Intro", "in": 1.0, "out": 4.5, "rating": 1, "note": "" })
        }

        SourceLabRangeRow {
            width: parent.width
            selected: true
            entry: ({ "type": "range", "name": "Reject", "in": 5.0, "out": 6.0, "rating": -1, "note": "" })
        }

        SourceLabRangeRow {
            width: parent.width
            noteOpen: true
            entry: ({ "type": "range", "name": "With note", "in": 7.0, "out": 9.0, "rating": 0, "note": "Check the audio here" })
        }

        SourceLabRangeRow {
            width: parent.width
            entry: ({ "type": "marker", "name": "Marker", "time": 3.2 })
        }

        SourceLabRangeRow {
            width: parent.width
            editing: true
            entry: ({ "type": "range", "name": "Renaming", "in": 0.0, "out": 1.0, "rating": 0, "note": "" })
        }
    }
}
