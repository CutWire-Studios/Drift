import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 120

    Flow {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingXl

        Repeater {
            model: ["star", "sparkles", "palette", "type", "captions", "audio", "mic", "scissors", "wand", "smile", "brain", "bot", "cpu", "zap", "layers", "file", "unknown-name"]

            ExtrasIcon {
                required property string modelData

                name: modelData
                iconSize: 24
            }
        }
    }
}
