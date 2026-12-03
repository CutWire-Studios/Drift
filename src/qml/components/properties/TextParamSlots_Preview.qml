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
            { "id": "amount", "label": "Amount", "type": "scalar", "min": 0, "max": 100, "step": 1, "unit": "%", "default": 50 },
            { "id": "speed", "label": "Speed", "type": "scalar", "min": 0, "max": 2, "step": 0.05, "default": 1 },
            { "id": "free", "label": "Unbounded", "type": "scalar", "default": 3 },
            { "id": "tint", "label": "Tint", "type": "color", "default": "#ff3b82f6" },
            { "id": "caption", "label": "Caption", "type": "text", "default": "Hello" },
            { "id": "origin", "label": "Origin", "type": "vec2", "default": [0.5, 0.5] },
            { "id": "mode", "label": "Mode", "type": "enum", "values": ["soft", "hard"], "default": "soft" },
            { "id": "flip", "label": "Flip", "type": "bool", "default": true }
        ]
        values: ({ "amount": 70 })
    }
}
