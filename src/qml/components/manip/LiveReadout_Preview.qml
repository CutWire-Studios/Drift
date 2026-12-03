import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 260

    Rectangle {
        anchors.fill: parent
        color: Theme.c.previewViewport.background
    }

    LiveReadout {
        text: "X 120  Y 48"
        pointer: Qt.point(40, 40)
        touch: false
    }
    LiveReadout {
        text: "Rotate 45.0"
        pointer: Qt.point(260, 60)
        touch: false
        editable: true
        unit: "deg"
    }
    LiveReadout {
        text: "Scale 120%"
        pointer: Qt.point(160, 220)
        touch: true
    }
}
