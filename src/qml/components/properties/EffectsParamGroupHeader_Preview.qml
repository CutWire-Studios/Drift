import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 80

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingSm

        EffectsParamGroupHeader {
            groupOpen: true
            groupTitle: "Light 1"
        }
        EffectsParamGroupHeader {
            groupOpen: false
            groupTitle: "Light 2"
        }
    }
}
