import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingXs

    TimelineToolbarToolButton {
        glyph: Theme.icons.mousePointer
        tooltip: "Select"
    }
    TimelineToolbarToolButton {
        glyph: Theme.icons.scissors
        tooltip: "Cut mode"
    }
    TimelineToolbarToolButton {
        glyph: Theme.icons.undo
        tooltip: "Undo"
        enabled: false
    }
}
