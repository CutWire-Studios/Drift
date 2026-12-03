import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: content.implicitHeight

    Column {
        id: content
        width: parent.width
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        UpscaleModelCard {
            width: parent.width - 2 * Theme.spacingMd
            model: ({ "name": "Real-ESRGAN General", "value": "general", "scale": 4, "content": ["general", "live"],
                      "summary": "Balanced upscaler for most footage." })
            speedLevel: 3
            perFrameText: "1.2 s / frame"
        }
        UpscaleModelCard {
            width: parent.width - 2 * Theme.spacingMd
            model: ({ "name": "Anime Fast", "value": "anime", "scale": 2, "content": ["anime"],
                      "summary": "Clean lines for drawings." })
            speedLevel: 5
            perFrameText: "0.3 s / frame"
            selected: true
        }
        UpscaleModelCard {
            width: parent.width - 2 * Theme.spacingMd
            model: ({ "name": "None", "value": "" })
            trailingGlyph: Theme.icons.chevronDown
        }
        UpscaleModelCard {
            width: parent.width - 2 * Theme.spacingMd
            model: ({ "name": "Disabled", "value": "x", "scale": 2, "summary": "Not available.", "custom": true })
            enabled: false
        }
    }
}
