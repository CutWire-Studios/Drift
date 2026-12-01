import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: content.implicitHeight

    Column {
        id: content
        width: parent.width
        padding: Theme.spacingMd
        spacing: Theme.spacingLg

        Vec2Param {
            width: parent.width - 2 * Theme.spacingMd
            effectIndex: -1
            procedural: true
            paramData: ({ "key": "center", "prop": "center", "label": "Center", "type": "vec2",
                          "min": 0, "max": 1, "value": 0.5, "valueY": 0.5, "default": 0.5, "defaultY": 0.5 })
        }
        Vec2Param {
            width: parent.width - 2 * Theme.spacingMd
            effectIndex: -1
            procedural: true
            paramData: ({ "key": "tint", "prop": "tint", "label": "Tint", "type": "vec2", "widget": "colorWheel",
                          "min": -1, "max": 1, "value": 0.3, "valueY": -0.2, "default": 0, "defaultY": 0 })
        }
    }
}
