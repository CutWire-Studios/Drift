import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 220

    // The sticker pack is an addon, so the real catalogue is empty on a fresh profile. These point
    // at the source tree's PNGs (PreviewMediaDir is tests/data/preview-media).
    readonly property string stickerDir: PreviewMediaDir + "/../../../resources/stickers/"

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.assetCardGap

        Repeater {
            model: [
                { id: "preview/apple", label: "Apple", path: stickerDir + "apple.png" },
                { id: "preview/balloon", label: "Balloon", path: stickerDir + "balloon.png" },
                { id: "preview/alien", label: "Alien", path: stickerDir + "alien.png" },
                { id: "preview/alarm", label: "Alarm clock (picked)", path: stickerDir + "alarm-clock.png" }
            ]

            StickerPresetCard {
                required property int index

                cardSize: 120
                picked: index === 3
            }
        }
    }
}
