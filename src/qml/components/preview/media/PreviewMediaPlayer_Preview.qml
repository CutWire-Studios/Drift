import QtQuick
import Drift

// The video item in each fill mode, one looping player per item, plus an audio-only player's
// state. Muted, so the fixture opens no audio device.
Item {
    id: root
    implicitWidth: 720
    implicitHeight: 340

    readonly property url video: "file://" + PreviewMediaDir + "/sunset-waves.mp4"
    readonly property url music: "file://" + PreviewMediaDir + "/music.mp3"
    readonly property bool previewReady: fitPlayer.duration > 0 && fitOut.frameSize.width > 0
                                         && cropOut.frameSize.width > 0 && musicPlayer.duration > 0

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        Rectangle {
            width: 200
            height: 280
            color: Theme.c.marketplace.previewBackground

            PreviewVideoOutput {
                id: fitOut
                anchors.fill: parent
                fillMode: PreviewVideoOutput.PreserveAspectFit
            }
            PreviewMediaPlayer {
                id: fitPlayer
                source: root.video
                videoOutput: fitOut
                loops: PreviewMediaPlayer.Infinite
                muted: true
                Component.onCompleted: play()
            }
        }

        Rectangle {
            width: 200
            height: 280
            color: Theme.c.marketplace.previewBackground

            PreviewVideoOutput {
                id: cropOut
                anchors.fill: parent
                fillMode: PreviewVideoOutput.PreserveAspectCrop
            }
            PreviewMediaPlayer {
                id: cropPlayer
                source: root.video
                videoOutput: cropOut
                muted: true
                Component.onCompleted: {
                    position = 4000
                    pause()
                }
            }
        }

        Column {
            spacing: Theme.spacingXs

            PreviewMediaPlayer {
                id: musicPlayer
                source: root.music
                muted: true
            }

            Text {
                color: Theme.c.marketplace.foreground
                font.family: Theme.fontFamily
                text: qsTr("Video: %1 ms of %2 ms").arg(fitPlayer.position).arg(fitPlayer.duration)
            }
            Text {
                color: Theme.c.marketplace.foreground
                font.family: Theme.fontFamily
                text: qsTr("Paused at 4 s: %1").arg(cropPlayer.playbackState === PreviewMediaPlayer.PausedState)
            }
            Text {
                color: Theme.c.marketplace.foreground
                font.family: Theme.fontFamily
                text: qsTr("Audio: %1 ms, %2").arg(musicPlayer.duration)
                          .arg(musicPlayer.playbackState === PreviewMediaPlayer.StoppedState ? "stopped" : "active")
            }
        }
    }
}
