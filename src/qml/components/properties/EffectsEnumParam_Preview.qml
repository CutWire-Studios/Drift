import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 140

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        EffectsEnumParam {
            row: ({ "paramData": { "type": "enum", "key": "mode", "label": "Mode", "value": 1, "options": ["Horizontal", "Vertical", "Both"] } })
        }
        EffectsEnumParam {
            row: ({ "paramData": { "type": "enum", "key": "edge", "label": "Edge", "value": 0, "options": ["Clamp", "Wrap"] } })
        }
    }
}
