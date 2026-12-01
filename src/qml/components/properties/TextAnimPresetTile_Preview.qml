import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 140

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingLg

        TextAnimPresetTile {
            presetId: ""
        }
        TextAnimPresetTile {
            presetId: "fade"
            label: qsTr("Fade")
        }
        TextAnimPresetTile {
            presetId: "anim:text_glyph_rise"
            label: qsTr("Glyph Rise")
            shader: true
        }
        TextAnimPresetTile {
            presetId: "anim:text_glyph_rise"
            label: qsTr("Glyph Rise")
            shader: true
            selected: true
        }
    }
}
