import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 480

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        PropertyKeyframeRow {
            width: parent.width
            propDef: ({ "key": "opacity", "label": "Opacity", "def": 1, "decimals": 2 })
            keyframeList: []
            useSlider: true
            sliderFrom: 0
            sliderTo: 1
            percent: true
        }
        PropertyKeyframeRow {
            width: parent.width
            propDef: ({ "key": "scale", "label": "Scale", "def": 1, "decimals": 2 })
            keyframeList: [{ "seconds": 0, "value": 1 }, { "seconds": 2, "value": 1.5 }]
            useSlider: true
            sliderFrom: 0
            sliderTo: 4
        }
        PropertyKeyframeRow {
            width: parent.width
            propDef: ({ "key": "rotation", "label": "Rotation", "def": 0, "decimals": 1 })
            keyframeList: []
            unit: "°"
        }
        PropertyKeyframeRow {
            width: parent.width
            propDef: ({ "key": "rotation", "label": "Rotation (turns)", "def": 810, "decimals": 1 })
            keyframeList: []
            useSlider: true
            turns: true
            sliderFrom: -180
            sliderTo: 180
            unit: "°"
        }
    }
}
