import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 260

    Component.onCompleted: {
        TouchDrag.kind = "media"
        TouchDrag.label = "sunset-waves.mp4"
        TouchDrag.glyph = Theme.icons.film
        TouchDrag.sceneX = 120
        TouchDrag.sceneY = 220
    }

    Component.onDestruction: TouchDrag.kind = ""

    TouchDragGhost {
        visible: TouchDrag.active
    }
}
