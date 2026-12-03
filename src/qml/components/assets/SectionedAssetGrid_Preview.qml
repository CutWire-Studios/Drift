import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 480

    SectionedAssetGrid {
        id: grid
        anchors.fill: parent
        categories: [{ id: "color", label: "Color" }, { id: "blur", label: "Blur" }, { id: "glitch", label: "Glitch" }]
        items: [
            { id: "c1", label: "Warm", category: "color" }, { id: "c2", label: "Cool", category: "color" },
            { id: "c3", label: "Noir", category: "color" }, { id: "c4", label: "Fade", category: "color" },
            { id: "c5", label: "Vivid", category: "color" }, { id: "c6", label: "Teal", category: "color" },
            { id: "b1", label: "Gaussian", category: "blur" }, { id: "b2", label: "Radial", category: "blur" },
            { id: "b3", label: "Zoom", category: "blur" }, { id: "g1", label: "RGB split", category: "glitch" },
            { id: "g2", label: "Scanlines", category: "glitch" }
        ]
        cardDelegate: Rectangle {
            required property var modelData

            width: grid.cardSize
            height: grid.cardSize
            radius: Theme.radiusMd
            color: Theme.c.panelFrame.background

            ThemedLabel {
                anchors.centerIn: parent
                text: modelData.label
            }
        }
    }
}
