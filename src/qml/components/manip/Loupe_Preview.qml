import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 300

    Rectangle {
        id: backdrop
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.c.previewViewport.background }
            GradientStop { position: 1; color: Theme.c.previewViewport.border }
        }

        Rectangle {
            x: 150
            y: 120
            width: 60
            height: 60
            radius: 30
            color: Theme.c.manipHandle.backgroundSelected
        }
    }

    Loupe {
        source: backdrop
        sourcePoint: Qt.point(180, 150)
        at: Qt.point(180, 220)
        active: true
    }
}
