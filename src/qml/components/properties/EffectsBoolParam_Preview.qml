import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 120

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        EffectsBoolParam {
            row: ({ "paramData": { "type": "bool", "key": "invert", "prop": "effect.0.invert", "label": "Invert", "value": true } })
        }
        EffectsBoolParam {
            row: ({ "paramData": { "type": "bool", "key": "mirror", "prop": "effect.0.mirror", "label": "Mirror", "value": false } })
        }
    }
}
