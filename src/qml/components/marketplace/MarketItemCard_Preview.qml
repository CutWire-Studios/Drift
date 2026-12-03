import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 360

    Flow {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingXl

        MarketItemCard {
            item: ({ id: "sample-effect", source: "community.sample", mediaKind: "effect", title: "Sample effect", subtitle: "Community add-on", thumbUrl: "" })
        }

        MarketItemCard {
            item: ({ id: "sample-audio", source: "community.sample", mediaKind: "audio", title: "Sample audio track", subtitle: "Music", thumbUrl: "" })
        }

        MarketItemCard {
            item: ({ id: "sample-look", source: "community.sample", mediaKind: "look", title: "Sample look with a long name that is cut", subtitle: "Colour", thumbUrl: "" })
        }

        MarketItemCard {
            item: ({ id: "sample-video", source: "stock.sample", mediaKind: "video", title: "Stock video without a thumbnail", subtitle: "", thumbUrl: "", width: 1920, height: 1080 })
        }

        MarketItemCard {
            item: ({ id: "sample-image", source: "stock.sample", mediaKind: "image", title: "Stock photo", subtitle: "", thumbUrl: "", width: 1200, height: 1600 })
        }

        MarketItemCard {
            compact: true
            item: ({ id: "sample-compact", source: "community.sample", mediaKind: "theme", title: "Compact card", subtitle: "Theme", thumbUrl: "" })
        }
    }
}
