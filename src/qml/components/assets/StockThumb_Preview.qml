import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 200

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        StockThumb {
            width: 160
            height: 90
            item: ({ id: "1", source: "preview", mediaKind: "video", durationMs: 12000, thumbUrl: "" })
        }
        StockThumb {
            width: 160
            height: 90
            current: true
            item: ({ id: "2", source: "preview", mediaKind: "image", durationMs: 0, thumbUrl: "" })
        }
        StockThumb {
            width: 160
            height: 90
            compact: true
            item: ({ id: "3", source: "preview", mediaKind: "video", durationMs: 95000, thumbUrl: "" })
        }
    }
}
