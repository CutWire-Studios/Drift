import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 140

    property real value: 0

    Rectangle {
        anchors.centerIn: parent
        width: 200
        height: Theme.controlHeight
        radius: Theme.radiusSm
        color: Theme.c.themedTextField.background

        ThemedLabel {
            anchors.centerIn: parent
            tone: "default"
            size: "sm"
            text: "Drag to scrub: " + parent.parent.value.toFixed(1)
        }

        ScrubArea {
            anchors.fill: parent
            onScrubbed: steps => parent.parent.value = steps
        }
    }
}
