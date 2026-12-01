import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 200

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.assetCardGap

        EffectStackCard {
            cardSize: 140
            modelData: ({ id: "a", label: "Warm film", labels: ["Color Grade", "Film Grain"] })
        }
        EffectStackCard {
            cardSize: 140
            modelData: ({ id: "b", label: "Dreamy glow with a very long name", labels: ["Blur", "Glow", "Vignette", "Chromatic Aberration", "Sharpen"] })
        }
    }
}
