import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 860

    Flickable {
        anchors.fill: parent
        contentHeight: col.height
        clip: true

        Column {
            id: col
            width: parent.width
            spacing: Theme.spacingSm

            ShadingLayerRow {
                position: 0
                count: 4
                expanded: true
                layerData: ({ "id": "l-stroke", "kind": "stroke", "enabled": true, "width": 4, "blend": "normal",
                              "strokeAlign": "outside", "join": "round", "cap": "round", "dash": "solid",
                              "paint": { "kind": "solid", "color": "#ff000000" } })
            }
            ShadingLayerRow {
                position: 1
                count: 4
                expanded: true
                layerData: ({ "id": "l-shadow", "kind": "shadow", "enabled": true, "blend": "normal", "opacity": 0.6,
                              "offsetX": 4, "offsetY": 6, "blur": 8,
                              "paint": { "kind": "solid", "color": "#ff000000" } })
            }
            ShadingLayerRow {
                position: 2
                count: 4
                expanded: false
                layerData: ({ "id": "l-fill", "kind": "fill", "enabled": true, "blend": "normal",
                              "paint": { "kind": "gradient",
                                         "gradient": { "kind": "linear", "angle": 90,
                                                       "stops": [{ "pos": 0, "color": "#fff97316" }, { "pos": 1, "color": "#ffec4899" }] } } })
            }
            ShadingLayerRow {
                position: 3
                count: 4
                expanded: false
                layerData: ({ "id": "l-glow", "kind": "glow", "enabled": false, "blend": "screen",
                              "paint": { "kind": "solid", "color": "#ff3b82f6" } })
            }
        }
    }
}
