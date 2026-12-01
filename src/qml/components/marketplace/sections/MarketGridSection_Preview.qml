import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 300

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

    MarketGridSection {
        anchors.fill: parent
        host: mockHost
        section: ({ id: "grid", type: "grid", title: "All items", searchable: true, source: { id: "none" } })
    }
}
