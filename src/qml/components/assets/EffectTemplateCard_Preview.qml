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
            model: EditorState.effectTemplateCatalog().slice(0, 4)

            EffectTemplateCard {
                cardSize: 120
            }
        }
    }
}
