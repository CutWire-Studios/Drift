import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 200

    MediaPreviewAudioPlaceholder {
        anchors.centerIn: parent
        assetName: "music.mp3"
    }
}
