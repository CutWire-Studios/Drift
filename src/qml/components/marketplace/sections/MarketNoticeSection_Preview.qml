import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 120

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

    MarketNoticeSection {
        anchors.fill: parent
        host: mockHost
        section: ({ type: "notice", tone: "warning", text: "This is a warning notice from the marketplace layout. It can wrap onto several lines when the text is long enough to need it." })
    }
}
