import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 160

    QtObject {
        id: host
        property int clipDataRevision: 0
    }

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        EffectsColorParam {
            inspector: host
            row: ({ "paramData": { "type": "color", "key": "tint", "prop": "effect.0.tint", "label": "Tint", "value": "#ff3b82f6" } })
        }
        EffectsColorParam {
            inspector: host
            row: ({ "paramData": { "type": "color", "key": "shadow", "prop": "effect.0.shadow", "label": "Shadow", "value": "#80e62828" } })
        }
    }
}
