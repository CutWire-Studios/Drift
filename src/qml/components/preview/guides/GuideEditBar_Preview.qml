import QtQuick
import Drift

Item {
    implicitWidth: 720
    implicitHeight: 220

    Rectangle {
        anchors.fill: parent
        color: Theme.c.previewViewport.letterbox
    }

    Item {
        width: parent.width
        height: 100

        GuideEditBar {
            setName: "Thirds"
            maxHintWidth: 420
        }
    }

    Item {
        y: 110
        width: parent.width
        height: 100

        GuideEditBar {
            setName: "A much longer custom guide set name"
            maxHintWidth: 200
        }
    }
}
