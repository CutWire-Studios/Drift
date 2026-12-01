import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 48

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacing2xl

        MarketSectionTab {
            modelData: ({ id: "stock", label: "Stock" })
            section: "stock"
        }
        MarketSectionTab {
            modelData: ({ id: "sfx", label: "Sound effects" })
            section: "stock"
        }
        MarketSectionTab {
            modelData: ({ id: "downloads", label: "Downloads" })
            section: "stock"
        }
    }
}
