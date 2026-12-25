import QtQuick
import Drift

Item {
    implicitWidth: 720
    implicitHeight: 520

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingLg

        GradientStopEditor {
            width: (parent.width - parent.spacing) / 2
            layerId: "l1"
            shadingLayer: ({ "id": "l1", "kind": "fill",
                      "paint": { "kind": "gradient",
                                 "gradient": { "kind": "linear", "angle": 90,
                                               "stops": [{ "pos": 0, "color": "#fff97316" },
                                                         { "pos": 0.5, "color": "#ffffffff" },
                                                         { "pos": 1, "color": "#ffec4899" }] } } })
        }
        GradientStopEditor {
            width: (parent.width - parent.spacing) / 2
            layerId: "l2"
            shadingLayer: ({ "id": "l2", "kind": "fill",
                      "paint": { "kind": "gradient",
                                 "gradient": { "kind": "radial",
                                               "stops": [{ "pos": 0, "color": "#ff22c55e" },
                                                         { "pos": 1, "color": "#ff3b82f6" }] } } })
        }
    }
}
