import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 220

    Item {
        id: mockHost

        readonly property bool compact: false
        readonly property real sidePadding: Theme.pagePadding
        readonly property Flickable flick: flickable
        readonly property var view: QtObject {
            readonly property string justAddedId: ""
            readonly property var timelineAdd: MarketTimelineAdd { }
        }

        function categoryFor(gridId) { return "" }
        function setCategory(gridId, category) { }
        function openItem(item) { }
        function openPage(id) { }
        function runAction(action) { }
        function quickAdd(item) { }
        function importUserPackage(url) { }

        Flickable {
            id: flickable
        }
    }

    MarketHeroSection {
        anchors.fill: parent
        host: mockHost
        section: ({ type: "hero", title: "Featured this week", subtitle: "Offline sample banner without an image", action: { type: "open-page", page: "x" } })
    }
}
