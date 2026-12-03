import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ColorSwatchField { hex: "#ffffffff" }
    ColorSwatchField { hex: "#ff6a3d" }
    ColorSwatchField { hex: "#802a9df4" }
    ColorSwatchField { hex: "#ff6a3d"; enabled: false }
}
