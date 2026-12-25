import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 220

    // The sticker pack is an addon, so the real catalogue is empty on a fresh profile and the source
    // tree has no sticker PNGs. These point at tracked PNGs instead (PreviewMediaDir is
    // tests/data/preview-media).
    readonly property string repoDir: PreviewMediaDir + "/../../../"

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.assetCardGap

        Repeater {
            model: [
                { id: "preview/apple", label: "Apple", path: repoDir + "effect-templates/anime_punch/thumbnail.png" },
                { id: "preview/balloon", label: "Balloon", path: repoDir + "effect-templates/beat_drop/thumbnail.png" },
                { id: "preview/alien", label: "Alien", path: repoDir + "effect-templates/bling_drop/thumbnail.png" },
                { id: "preview/alarm", label: "Alarm clock (picked)", path: repoDir + "effect-templates/blur_behind/thumbnail.png" }
            ]

            StickerPresetCard {
                required property int index

                cardSize: 120
                picked: index === 3
            }
        }
    }
}
