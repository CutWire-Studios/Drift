import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    EasingPicker {
        width: 272
        mode: "curve"
        currentSpec: ({ "kind": "bezier", "x1": 0.42, "y1": 0, "x2": 0.58, "y2": 1 })
        styles: EditorState.curveStyles("fade")
        unitRange: true
    }
    EasingPicker {
        width: 272
        mode: "curve"
        styles: EditorState.curveStyles("fade")
        currentStyle: "smooth"
        unitRange: true
    }
}
