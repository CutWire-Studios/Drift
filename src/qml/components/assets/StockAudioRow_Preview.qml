import QtQuick
import QtMultimedia
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 200

    MediaPlayer {
        id: player

        property string itemId: ""
    }

    Column {
        anchors.fill: parent
        spacing: Theme.spacingXs

        StockAudioRow {
            width: parent.width
            previewPlayer: player
            modelData: ({ id: "a1", title: "Calm piano loop", subtitle: "Ambient", durationMs: 125000,
                          previewUrl: "", source: "preview" })
        }
        StockAudioRow {
            width: parent.width
            previewPlayer: player
            modelData: ({ id: "a2", title: "Upbeat acoustic", subtitle: "Folk", durationMs: 98000,
                          previewUrl: "", source: "preview" })
        }
    }
}
