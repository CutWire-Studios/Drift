import QtQuick
import QtMultimedia
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 260

    MediaPlayer {
        id: player

        property string soundId: ""
    }

    Column {
        anchors.fill: parent
        spacing: Theme.spacingXs

        SfxSoundRow {
            width: parent.width
            previewPlayer: player
            modelData: ({ id: "s1", title: "Cinematic whoosh", durationMs: 1800, previewUrl: "", source: "preview" })
        }
        SfxSoundRow {
            width: parent.width
            previewPlayer: player
            justAddedId: "s2"
            modelData: ({ id: "s2", title: "Door slam", durationMs: 62000, previewUrl: "", source: "preview" })
        }
        SfxSoundRow {
            width: 380
            compact: true
            previewPlayer: player
            modelData: ({ id: "s3", title: "Rain on a window", durationMs: 9000, previewUrl: "", source: "preview" })
        }
    }
}
