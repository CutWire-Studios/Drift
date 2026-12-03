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
            model: EditorState.effectCatalog().slice(0, 4)

            EffectPresetCard {
                cardSize: 120
            }
        }
    }
}
