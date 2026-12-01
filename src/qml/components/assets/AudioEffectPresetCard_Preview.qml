import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 220

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.assetCardGap

        Repeater {
            model: EditorState.audioEffectCatalog().slice(0, 4)

            AudioEffectPresetCard {
                cardSize: 120
            }
        }
    }
}
