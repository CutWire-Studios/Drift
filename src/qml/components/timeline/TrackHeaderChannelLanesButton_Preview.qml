import QtQuick
import Drift

Item {
    implicitWidth: 160
    implicitHeight: 80

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    QtObject {
        id: stubColumn
        property var tracks: EditorState.tracks
        function growRowForChannelLanes(trackIndex, channels) {
        }
    }

    // A real header repeats over the tracks, so create one button per existing track.
    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingLg

        Repeater {
            model: mock.ready ? Math.min(2, stubColumn.tracks.length) : 0

            Item {
                required property int index

                width: 24
                height: 24
                TrackHeaderChannelLanesButton {
                    column: stubColumn
                    trackIndex: parent.index
                    shown: true
                }
            }
        }
    }
}
