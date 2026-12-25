import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 420

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        NodeInputControl {
            width: parent.width
            height: 28
            nodeId: "n1"
            controller: Forge
            port: ({ "id": "amount", "type": "float", "value": 0.4, "hasMin": true, "min": 0, "hasMax": true, "max": 1, "hasStep": true, "step": 0.01 })
        }

        NodeInputControl {
            width: parent.width
            height: 28
            nodeId: "n1"
            controller: Forge
            port: ({ "id": "enabled", "type": "bool", "value": true })
        }

        NodeInputControl {
            width: parent.width
            height: 28
            nodeId: "n1"
            controller: Forge
            port: ({ "id": "tint", "type": "color", "value": [0.9, 0.4, 0.2, 1] })
        }

        NodeInputControl {
            width: parent.width
            height: 28
            nodeId: "n1"
            controller: Forge
            port: ({ "id": "offset", "type": "vec2", "value": [0.25, 0.75] })
        }

        NodeInputControl {
            width: parent.width
            height: 28
            nodeId: "n1"
            controller: Forge
            port: ({ "id": "angle", "type": "float", "widget": "angle", "value": 45, "hasMin": true, "min": 0, "hasMax": true, "max": 360 })
        }

        NodeInputControl {
            width: parent.width
            height: 28
            nodeId: "n1"
            controller: Forge
            port: ({ "id": "seed", "type": "int", "widget": "seed", "value": 42 })
        }

        NodeInputControl {
            width: parent.width
            height: 28
            nodeId: "n1"
            controller: Forge
            port: ({ "id": "mode", "type": "string", "widget": "choice", "value": "b", "hasOptions": true, "options": [{ "value": "a", "label": "Alpha" }, { "value": "b", "label": "Beta" }] })
        }
    }
}
