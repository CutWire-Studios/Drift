import QtQuick
import Drift

Item {
    id: root

    implicitWidth: 160
    implicitHeight: 80

    property int musicTrack: -1
    property bool musicPlaced: false
    readonly property bool previewReady: mock.ready && root.musicTrack >= 0

    PreviewMockData {
        id: mock

        onReadyChanged: if (ready)
            AssetLibrary.importUrlsAsync(["file://" + encodeURI(root.stereoPath)])
    }

    // The sample videos have no audio and music.mp3 is mono, so a stereo impulse response from the
    // source tree goes on an audio track: the button only shows on a track whose audio has more than
    // one channel.
    readonly property string stereoPath: PreviewMediaDir + "/../../../resources/forge/ir/hall.wav"

    Timer {
        interval: 100
        repeat: true
        running: mock.ready && root.musicTrack < 0
        onTriggered: {
            const asset = AssetLibrary.indexOfId(AssetLibrary.assetIdForPath(root.stereoPath))
            if (asset < 0 || AssetLibrary.isImportPending(AssetLibrary.assetIdAt(asset)))
                return
            // The mock project has video tracks only, so the music gets an audio track of its own.
            if (!root.musicPlaced) {
                EditorState.addClipFromAssetOnNewTrack(asset, 0)
                root.musicPlaced = true
            }
            for (let i = 0; i < EditorState.trackCount; ++i) {
                if (EditorState.trackMaxChannelCount(i) > 1) {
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
