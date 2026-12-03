import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    TextStylePackThumb { }
    TextStylePackThumb { presetId: EditorState.textPresets()[0].id }
    TextStylePackThumb { presetId: EditorState.textPresets()[0].id; selected: true }
    TextStylePackThumb { presetId: EditorState.textPresets()[0].id; hovered: true }
}
