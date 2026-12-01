import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 240

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.assetCardGap

        Repeater {
            model: EditorState.transitionKinds().slice(0, 4)

            TransitionPresetCard {
                required property int index

                cardSize: 120
                selected: index === 1
                draggable: index !== 2
            }
        }
    }
}
