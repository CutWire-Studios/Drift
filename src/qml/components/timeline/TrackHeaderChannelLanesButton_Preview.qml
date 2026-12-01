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

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingLg

        Item {
            width: 24
            height: 24
            TrackHeaderChannelLanesButton {
                column: stubColumn
                trackIndex: 0
                shown: true
            }
        }
        Item {
            width: 24
            height: 24
            TrackHeaderChannelLanesButton {
                column: stubColumn
                trackIndex: 1
                shown: true
            }
        }
    }
}
