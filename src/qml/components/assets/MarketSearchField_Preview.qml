import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 180

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        MarketSearchField {
            width: parent.width
            placeholderText: "Search stock footage"
        }
        MarketSearchField {
            width: parent.width
            text: "ocean waves"
        }
        MarketSearchField {
            width: parent.width
            text: "ocean waves"
            busy: true
        }
    }
}
