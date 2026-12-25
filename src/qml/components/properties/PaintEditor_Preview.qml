import QtQuick
import Drift

Item {
    implicitWidth: 720
    implicitHeight: 560

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingLg

        PaintEditor {
            width: (parent.width - parent.spacing * 2) / 3
            layerId: "l1"
            shadingLayer: ({ "id": "l1", "kind": "fill", "paint": { "kind": "solid", "color": "#ff3b82f6" } })
        }
        PaintEditor {
            width: (parent.width - parent.spacing * 2) / 3
            layerId: "l2"
            shadingLayer: ({ "id": "l2", "kind": "fill",
                      "paint": { "kind": "gradient",
                                 "gradient": { "kind": "linear", "angle": 45,
                                               "stops": [{ "pos": 0, "color": "#fff97316" },
                                                         { "pos": 1, "color": "#ffec4899" }] } } })
        }
        PaintEditor {
            width: (parent.width - parent.spacing * 2) / 3
            layerId: "l3"
            shadingLayer: ({ "id": "l3", "kind": "fill", "paint": { "kind": "texture", "texture": { "path": "" } } })
        }
    }
}
