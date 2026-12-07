import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 240

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        DriftAssetCard {
            width: 160
            asset: ({ title: "Lottie confetti", subtitle: "Animation", mediaKind: "lottie", width: 400, height: 300,
                      durationMs: 3000, extra: ({ slotCount: 2 }) })
        }
        DriftAssetCard {
            width: 160
            justAdded: true
            asset: ({ title: "Title pack", subtitle: "Template", mediaKind: "template", durationMs: 0,
                      variants: [{ id: "a" }, { id: "b" }, { id: "c" }] })
        }
        DriftAssetCard {
            width: 160
            actionLabel: "Install"
            asset: ({ title: "A very long asset name that wraps", subtitle: "Face prop", mediaKind: "face-prop" })
        }
    }
}
