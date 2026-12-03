import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 600

    Rectangle {
        anchors.fill: parent
        color: Theme.c.marketplace.background
    }

    MarketplacePage {
        anchors.fill: parent
        page: ({ id: "sample", title: "Sample", sections: [
            { id: "notice", type: "notice", tone: "info", text: "Listings need a network connection. Offline, the shelves below stay hidden." },
            { id: "hero", type: "hero", title: "Featured this week", subtitle: "Sample banner", action: { type: "open-page", page: "sample" } },
            { id: "unknown", type: "not-a-section" }
        ] })
        view: QtObject {
            readonly property string justAddedId: ""
            readonly property var timelineAdd: MarketTimelineAdd { }
            function showItem(item) { }
            function selectPage(id) { }
            function runAction(action) { }
            function quickAdd(item) { }
        }
    }
}
