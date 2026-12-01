import QtQuick
import Drift

Item {
    id: root

    implicitWidth: 160
    implicitHeight: 80

    property int musicTrack: -1
    readonly property bool previewReady: mock.ready && root.musicTrack >= 0

    PreviewMockData {
        id: mock
    }

    // The sample videos have no audio, so the stereo music.mp3 goes on an audio track: the button
    // only shows on a track whose audio has more than one channel.
    Timer {
        interval: 100
        repeat: true
        running: mock.ready && root.musicTrack < 0
        onTriggered: {
            const asset = AssetLibrary.indexOfId(AssetLibrary.assetIdForPath(PreviewMediaDir + "/music.mp3"))
            if (asset < 0 || AssetLibrary.isImportPending(AssetLibrary.assetIdAt(asset)))
                return
            for (let i = 0; i < EditorState.trackCount; ++i) {
                if (EditorState.trackAcceptsAsset(i, asset)) {
                    EditorState.addClipFromAssetAt(asset, i, 0)
                    root.musicTrack = i
                    return
                }
            }
        }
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
            scale: 2.5

            Loader {
                anchors.fill: parent
                active: root.musicTrack >= 0

                sourceComponent: TrackHeaderChannelLanesButton {
                    column: stubColumn
                    trackIndex: root.musicTrack
                    shown: true
                }
            }
        }
    }
}
