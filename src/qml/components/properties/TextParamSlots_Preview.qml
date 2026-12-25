import QtQuick
import Drift

Item {
    implicitWidth: 340
    implicitHeight: 480

    TextParamSlots {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        showReset: true
        specs: [
            { "id": "amount", "label": "Amount", "type": "scalar", "min": 0, "max": 100, "step": 1, "unit": "%", "defaultValue": 50 },
            { "id": "speed", "label": "Speed", "type": "scalar", "min": 0, "max": 2, "step": 0.05, "defaultValue": 1 },
            { "id": "free", "label": "Unbounded", "type": "scalar", "defaultValue": 3 },
            { "id": "tint", "label": "Tint", "type": "color", "defaultValue": "#ff3b82f6" },
            { "id": "caption", "label": "Caption", "type": "text", "defaultValue": "Hello" },
            { "id": "origin", "label": "Origin", "type": "vec2", "defaultValue": [0.5, 0.5] },
            { "id": "mode", "label": "Mode", "type": "enum", "values": ["soft", "hard"], "defaultValue": "soft" },
            { "id": "flip", "label": "Flip", "type": "bool", "defaultValue": true }
        ]
        values: ({ "amount": 70 })
    }
}
