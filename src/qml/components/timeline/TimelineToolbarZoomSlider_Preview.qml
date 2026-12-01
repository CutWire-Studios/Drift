import QtQuick
import Drift

Item {
    implicitWidth: 200
    implicitHeight: 40

    QtObject {
        id: stubPanel
        property real zoom: 1
        property real minZoom: 0.1
        property real maxZoom: 10
        function setZoom(z) {
            zoom = z
        }
    }

    TimelineToolbarZoomSlider {
        x: Theme.spacingMd
        panel: stubPanel
    }
}
