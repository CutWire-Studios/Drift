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

    // A real header always has its track, so create the buttons only once the mock has placed clips.
    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingLg

        Repeater {
            model: mock.ready ? 2 : 0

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
