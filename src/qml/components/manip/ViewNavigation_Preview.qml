import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 360

    PreviewViewport {
        id: vp
        anchors.fill: parent
    }

    ViewNavigation {
        anchors.fill: parent
        viewport: vp
    }

    Text {
        x: Theme.spacingLg
        y: Theme.spacingLg
        text: "Ctrl+wheel zooms, middle-drag pans: x%1 (%2, %3)".arg(vp.userZoom.toFixed(2)).arg(vp.panX.toFixed(0)).arg(vp.panY.toFixed(0))
        color: Theme.c.previewViewport.border
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeSm
    }
}
