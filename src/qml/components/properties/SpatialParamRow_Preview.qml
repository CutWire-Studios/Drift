import QtQuick
import Drift

Column {
    id: root

    readonly property real rowWidth: width - 2 * padding

    width: 360
    spacing: Theme.spacingLg
    padding: Theme.spacingLg

    SpatialParamRow {
        width: root.rowWidth
        label: qsTr("Direction")
        propKey: "direction"
        keyKind: "position"
        value: 45
        minimum: -180
        maximum: 180
        defaultValue: 0
        unit: qsTr("deg")
        decimals: 0
    }

    SpatialParamRow {
        width: root.rowWidth
        label: qsTr("Distance")
        propKey: "distance"
        keyKind: "position"
        value: 3.2
        minimum: 0.2
        maximum: 30
        defaultValue: 1
        logScale: true
        unit: qsTr("m")
        keyframeList: [{ "seconds": 0, "value": 1 }, { "seconds": 2, "value": 3 }]
    }

    SpatialParamRow {
        width: root.rowWidth
        enabled: false
        label: qsTr("Room amount")
        propKey: "roomSend"
        keyKind: "roomSend"
        value: 1
        minimum: 0
        maximum: 2
        defaultValue: 1
        displayFactor: 100
        unit: "%"
        decimals: 0
    }
}
