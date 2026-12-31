import QtQuick
import Drift

Item {
    implicitWidth: 1120
    implicitHeight: 400

    EffectStacksSection {
        width: parent.width / 2
        height: parent.height
    }

    EffectStacksSection {
        x: parent.width / 2
        width: parent.width / 2
        height: parent.height
        audioOnly: true
    }
}
