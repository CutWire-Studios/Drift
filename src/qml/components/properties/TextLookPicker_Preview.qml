import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 160

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        TextLookPicker {
            width: parent.width
            lookId: ""
            sampleText: "Aa"
        }
        TextLookPicker {
            width: parent.width
            lookId: "neon"
            sampleText: "Drift"
            fontWeight: 700
        }
    }
}
